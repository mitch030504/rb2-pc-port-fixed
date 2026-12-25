#include "spring_bones.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <numbers>
#include <stdexcept>
#include <utility>

#include "third_party/nlohmann/json.hpp"

namespace rb2::modloader {
namespace {

using Json = nlohmann::json;

constexpr float kGravity = 1.f / 7200;  // half a sixtieth of a second, squared
constexpr float kDegrees = 180 / std::numbers::pi_v<float>;
constexpr int kGround = 0, kCharge = 0x37;      // actions of the game
constexpr std::array kCurveNames{"damping", "stiffness", "radius", "limit_angle", "world_damping_location", "world_damping_rotation"};

Vec3 operator+(const Vec3& a, const Vec3& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
Vec3 operator-(const Vec3& a, const Vec3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Vec3 operator*(const Vec3& a, float by) { return {a[0] * by, a[1] * by, a[2] * by}; }
float dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vec3 cross(const Vec3& a, const Vec3& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
float size(const Vec3& a) { return std::sqrt(dot(a, a)); }
Vec3 unit(const Vec3& a) {
    const float length = size(a);
    return length > 1e-8f ? a * (1 / length) : Vec3{};
}
Vec3 operator*(const Vec3& a, const Axes& by) { return by[0] * a[0] + by[1] * a[1] + by[2] * a[2]; }
Axes operator*(const Axes& a, const Axes& by) { return {a[0] * by, a[1] * by, a[2] * by}; }
Axes turned_round(const Axes& a) { return {{{a[0][0], a[1][0], a[2][0]}, {a[0][1], a[1][1], a[2][1]}, {a[0][2], a[1][2], a[2][2]}}}; }

std::optional<Axes> inverse(const Axes& a) {
    const Axes columns{cross(a[1], a[2]), cross(a[2], a[0]), cross(a[0], a[1])};
    const float volume = dot(a[0], columns[0]);
    if (!(std::abs(volume) > 1e-12f)) return std::nullopt;
    return turned_round({columns[0] * (1 / volume), columns[1] * (1 / volume), columns[2] * (1 / volume)});
}

// The shortest turn from one direction to another, but by no more than `most` radians.
Axes turn(const Vec3& from, const Vec3& to, float most = 10) {
    const Vec3 across = cross(from, to);
    const float sine = size(across);
    if (sine < 1e-7f) return Placed().axes;
    const float angle = std::min(std::atan2(sine, dot(from, to)), most), c = std::cos(angle), s = std::sin(angle);
    const Vec3 n = across * (1 / sine);
    Axes out;
    for (int i = 0; i < 3; ++i) {
        Vec3 axis{};
        axis[i] = 1;
        out[i] = axis * c + cross(n, axis) * s + n * (n[i] * (1 - c));
    }
    return out;
}

bool is_finite(const Vec3& a) { return std::isfinite(a[0]) && std::isfinite(a[1]) && std::isfinite(a[2]); }

Vec3 nearest(const Vec3& a, const Vec3& b, const Vec3& to) {
    const Vec3 along = b - a;
    const float length = dot(along, along);
    return length < 1e-12f ? a : a + along * std::clamp(dot(to - a, along) / length, 0.f, 1.f);
}

// Numbers of a file: a thousand metres are more than any model has, and keep every step finite.
float number(const Json& value) {
    const double out = value.get<double>();
    if (!(std::abs(out) <= 1000)) throw std::runtime_error("a number is too large");
    return float(out);
}
float number(const Json& from, const char* name, float without) { return from.contains(name) ? number(from.at(name)) : without; }
Vec3 numbers(const Json& from, const char* name) {
    const Json& value = from.at(name);
    if (!value.is_array() || value.size() != 3) throw std::runtime_error(std::string(name) + " is not three numbers");
    return {number(value[0]), number(value[1]), number(value[2])};
}

std::map<std::string, float> numbers_by_bone(const Json& from, const char* name) {
    std::map<std::string, float> out;
    const Json values = from.value(name, Json::object());
    for (const auto& [bone, value] : values.items()) out[bone] = number(value);
    return out;
}

SwingWind read_wind(const Json& from) {
    SwingWind wind{.speed = number(from, "speed", 0), .scale = number(from, "scale", 1), .snake = from.value("snake", false), .random_time = from.value("random_time", false), .curves = {}};
    wind.charge_speed = number(from, "charge_speed", wind.speed);
    const Json curves = from.value("curves", Json::array());
    for (const Json& value : curves) {
        SwingWind::Curve curve{number(value, "key", 0), std::max(number(value, "length", 1), .05f), {}};
        const Json samples = value.value("samples", Json::array());
        for (const Json& sample : samples) curve.samples.push_back(number(sample));
        if (curve.samples.size() > 1) wind.curves.push_back(std::move(curve));
    }
    std::ranges::stable_sort(wind.curves, {}, &SwingWind::Curve::key);
    return wind;
}

SwingChain read_chain(const Json& from, float strength) {
    SwingChain chain;
    chain.root = from.at("root").get<std::string>();
    if (from.contains("exclude")) chain.without = from["exclude"].get<std::vector<std::string>>();
    const Json curves = from.value("curves", Json::object());
    for (size_t i = 0; i < kCurveNames.size(); ++i) {
        chain.base[i] = number(from, kCurveNames[i], chain.base[i]);
        if (curves.contains(kCurveNames[i]))
            for (const Json& sample : curves[kCurveNames[i]]) chain.curves[i].push_back(number(sample));
    }
    chain.tip = std::max(number(from, "dummy_bone_length", 0), 0.f);
    chain.jump = number(from, "teleport_distance", chain.jump), chain.turn = number(from, "teleport_rotation", chain.turn);
    chain.by_number = from.value("depth_rate", false);
    chain.offset = int(number(from, "depth_rate_offset", 0));
    if (from.contains("gravity")) chain.gravity = numbers(from, "gravity");
    chain.tail = from.value("tail", false), chain.cloth = from.value("cloth", false) || chain.root.starts_with("SKT");
    if (chain.tail || from.contains("strength")) chain.strength = std::clamp(number(from, "strength", strength), .05f, 1.f);
    if (chain.tail) chain.stopped_from = int(number(from, "collide_from_depth", 0));
    if (chain.tail && from.contains("wind") && from["wind"].is_object()) chain.wind = read_wind(from["wind"]);
    const auto limits = [&](const char* name, SwingLimit::Kind kind) {
        for (const Json& value : from.value(name, Json::array())) {
            SwingLimit limit{.kind = kind, .bone = value.at("bone").get<std::string>(), .only = value.value("only", "")};
            limit.a = numbers(value, kind == SwingLimit::kSphere ? "center" : kind == SwingLimit::kCapsule ? "a" : "point");
            if (kind != SwingLimit::kSphere) limit.b = numbers(value, kind == SwingLimit::kCapsule ? "b" : "normal");
            if (kind != SwingLimit::kPlane) limit.radius = number(value.at("radius"));
            limit.inside = kind == SwingLimit::kSphere && value.value("inner", false);
            chain.limits.push_back(std::move(limit));
        }
    };
    limits("spheres", SwingLimit::kSphere), limits("capsules", SwingLimit::kCapsule), limits("planes", SwingLimit::kPlane);
    return chain;
}

// Between plain samples from the root to the tip.
float at(const std::vector<float>& curve, float part) {
    if (curve.empty()) return 1;
    const float where = std::clamp(part, 0.f, 1.f) * float(curve.size() - 1);
    const size_t first = size_t(where);
    return first + 1 < curve.size() ? std::lerp(curve[first], curve[first + 1], where - float(first)) : curve.back();
}

using Quat = std::array<float, 4>;

// Any number, but one that can be worked with: rigs have lengths in centimetres, and numbers that say where in their memory something is.
float rig_number(const Json& value) {
    const double out = value.get<double>();
    if (!(std::abs(out) <= 1e9)) throw std::runtime_error("a number is too large");
    return float(out);
}

template <size_t N>
void read_numbers(const Json& from, const char* name, std::array<float, N>& to) {
    if (!from.contains(name)) return;
    if (!from[name].is_array() || from[name].size() != N) throw std::runtime_error(std::string(name) + " has not as many numbers as it should have");
    for (size_t i = 0; i < N; ++i) to[i] = rig_number(from[name][i]);
}

BoneRig read_rig(const Json& from) {
    BoneRig rig;
    const Json none = Json::array(), bones = from.value("bones", none), controls = from.value("controls", none), memory = from.value("memory", none), steps = from.value("ops", none);
    for (const Json& bone : bones) {
        BoneRig::Bone& to = rig.bones.emplace_back();
        to.name = bone.at("name").get<std::string>(), to.parent = bone.value("parent", -1);
        if (to.parent >= int(bones.size())) throw std::runtime_error("a rig has no bone " + std::to_string(to.parent));
        std::array<float, 16> offset{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        read_numbers(bone, "o", offset), read_numbers(bone, "local", to.rest);
        for (size_t i = 0; i < 12; ++i)
            if (i % 4 < 3) to.offset.axes[i / 4][i % 4] = offset[i];
        to.offset.place = {offset[12], offset[13], offset[14]};
    }
    for (const Json& control : controls) rig.controls.push_back({0, 0, 0, 1, 0, 0, 0, 1, 1, 1}), read_numbers(control, "global", rig.controls.back());
    for (const Json& value : memory) rig.memory.push_back(rig_number(value));
    for (const Json& step : steps)
        for (rig.steps.emplace_back(); const Json& value : step) rig.steps.back().push_back(rig_number(value));
    return rig;
}

Placed operator*(const Placed& a, const Placed& by) { return {a.axes * by.axes, a.place * by.axes + by.place}; }
std::optional<Placed> inverse(const Placed& a) {
    const auto axes = inverse(a.axes);
    return axes ? std::optional(Placed{*axes, a.place * -1 * *axes}) : std::nullopt;
}

Quat unit(const Quat& q) {
    const float length = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    return length > 1e-12f ? Quat{q[0] / length, q[1] / length, q[2] / length, q[3] / length} : Quat{0, 0, 0, 1};
}
Quat operator*(const Quat& a, const Quat& b) {
    return {a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1], a[3] * b[1] + a[1] * b[3] + a[2] * b[0] - a[0] * b[2], a[3] * b[2] + a[2] * b[3] + a[0] * b[1] - a[1] * b[0],
            a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]};
}
Quat back(const Quat& q) { return {-q[0], -q[1], -q[2], q[3]}; }
Axes axes_of(const Quat& q) {
    const auto [x, y, z, w] = q;
    return {{{1 - 2 * (y * y + z * z), 2 * (x * y + w * z), 2 * (x * z - w * y)}, {2 * (x * y - w * z), 1 - 2 * (x * x + z * z), 2 * (y * z + w * x)}, {2 * (x * z + w * y), 2 * (y * z - w * x), 1 - 2 * (x * x + y * y)}}};
}
Quat between(const Quat& a, Quat b, float part) {
    float same = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3], left = 1 - part;
    if (same < 0) b = {-b[0], -b[1], -b[2], -b[3]}, same = -same;
    if (same < .9999f) {
        const float angle = std::acos(same), sine = std::sin(angle);
        left = std::sin(left * angle) / sine, part = std::sin(part * angle) / sine;
    }
    return unit({a[0] * left + b[0] * part, a[1] * left + b[1] * part, a[2] * left + b[2] * part, a[3] * left + b[3] * part});
}

BoneRig::Transform transform_of(const Placed& from) {
    const Vec3 sizes{size(from.axes[0]), size(from.axes[1]), size(from.axes[2])};
    const Axes m{unit(from.axes[0]), unit(from.axes[1]), unit(from.axes[2])};
    // The largest of the four numbers first, so that nothing is divided by almost nothing.
    const std::array<float, 4> squares{1 + m[0][0] - m[1][1] - m[2][2], 1 - m[0][0] + m[1][1] - m[2][2], 1 - m[0][0] - m[1][1] + m[2][2], 1 + m[0][0] + m[1][1] + m[2][2]};
    const float wx = m[1][2] - m[2][1], wy = m[2][0] - m[0][2], wz = m[0][1] - m[1][0], xy = m[0][1] + m[1][0], xz = m[0][2] + m[2][0], yz = m[1][2] + m[2][1];
    const std::array<Quat, 4> all{{{squares[0], xy, xz, wx}, {xy, squares[1], yz, wy}, {xz, yz, squares[2], wz}, {wx, wy, wz, squares[3]}}};
    const Quat turn = unit(all[size_t(std::ranges::max_element(squares) - squares.begin())]);
    return {turn[0], turn[1], turn[2], turn[3], from.place[0], from.place[1], from.place[2], sizes[0], sizes[1], sizes[2]};
}
Placed placed(const BoneRig::Transform& t) {
    Axes axes = axes_of(unit(Quat{t[0], t[1], t[2], t[3]}));
    for (size_t i = 0; i < 3; ++i) axes[i] = axes[i] * t[7 + i];
    return {axes, {t[4], t[5], t[6]}};
}

// From the space of the game to the one of a rig: centimetres, the first axis the other way round, the last two changed. And back.
constexpr Placed kToRig{{{{-100, 0, 0}, {0, 0, 100}, {0, 100, 0}}}}, kFromRig{{{{-.01f, 0, 0}, {0, 0, .01f}, {0, .01f, 0}}}};

// The numbers that the steps of a rig work with. A place that it does not have reads as 0 and takes nothing.
class RigMemory {
public:
    explicit RigMemory(std::vector<float> values) : values_(std::move(values)) {}
    bool has(size_t index, size_t count) const { return index <= values_.size() && count <= values_.size() - index; }
    float at(size_t index) const { return index < values_.size() ? values_[index] : 0; }
    void set(size_t index, float value) {
        if (index < values_.size()) values_[index] = value;
    }
    template <size_t N>
    std::array<float, N> get(size_t index) const {
        std::array<float, N> out;
        for (size_t i = 0; i < N; ++i) out[i] = at(index + i);
        return out;
    }
    template <size_t N>
    void set(size_t index, const std::array<float, N>& values) {
        for (size_t i = 0; i < N; ++i) set(index + i, values[i]);
    }

private:
    std::vector<float> values_;
};

// A place in the memory that a step names: the first if it names none, one that is not there if it is below 0.
size_t place_in(const std::vector<float>& step, size_t i) { return i >= step.size() ? 0 : step[i] < 0 ? size_t(1) << 40 : size_t(step[i]); }

float half_turn(float degrees) { return degrees - 360 * std::ceil((degrees - 180) / 360); }  // more than -180, up to 180

// Step 3: (3, what, places in the memory...).
void calculate(const std::vector<float>& step, RigMemory& memory) {
    const auto place = [&](size_t i) { return place_in(step, i); };
    const size_t a = place(2), b = place(3), c = place(4), d = place(5);
    const float x = memory.at(a), y = memory.at(b);
    switch (place(1)) {
    case 0: {  // a turn as pitch, yaw and roll in degrees
        const Quat q = unit(memory.get<4>(a));
        const float up = q[2] * q[0] - q[3] * q[1], yaw = std::atan2(2 * (q[3] * q[2] + q[0] * q[1]), 1 - 2 * (q[1] * q[1] + q[2] * q[2])) * kDegrees, twice = std::atan2(q[0], q[3]) * 2 * kDegrees;
        if (up < -.4999995f) memory.set(b, Vec3{-90, yaw, half_turn(-yaw - twice)});
        else if (up > .4999995f) memory.set(b, Vec3{90, yaw, half_turn(yaw - twice)});
        else memory.set(b, Vec3{std::asin(2 * up) * kDegrees, yaw, std::atan2(-2 * (q[3] * q[0] + q[1] * q[2]), 1 - 2 * (q[0] * q[0] + q[1] * q[1])) * kDegrees});
        break;
    }
    case 1: {  // and back
        const Vec3 half = memory.get<3>(a) * (.5f / kDegrees);
        const float sp = std::sin(half[0]), cp = std::cos(half[0]), sy = std::sin(half[1]), cy = std::cos(half[1]), sr = std::sin(half[2]), cr = std::cos(half[2]);
        memory.set(b, Quat{cr * sp * sy - sr * cp * cy, -cr * sp * cy - sr * cp * sy, cr * cp * sy - sr * sp * cy, cr * cp * cy + sr * sp * sy});
        break;
    }
    case 2: {  // the part of a turn that is not round an axis, and the part that is
        const Quat q = memory.get<4>(a);
        const Vec3 axis = memory.get<3>(b), along = size(axis) > 1e-8f ? unit(axis) : Vec3{}, round = along * dot(along, {q[0], q[1], q[2]});
        const Quat twist = unit(Quat{round[0], round[1], round[2], q[3]});
        const bool has = size(along) > 0 && std::hypot(size(round), q[3]) > 1e-12f;
        memory.set(c, has ? q * back(twist) : Quat{0, 0, 0, 1}), memory.set(d, has ? twist : Quat{0, 0, 0, 1});
        break;
    }
    case 3: memory.set(c, memory.get<4>(a) * memory.get<4>(b)); break;
    case 4: memory.set(b, back(unit(memory.get<4>(a)))); break;
    case 5: memory.set(c, std::min(x, y)); break;
    case 6: memory.set(c, std::max(x, y)); break;
    case 7: memory.set(c, x + y); break;
    case 8: {  // from one span to another: value, its two ends, the ends of the other, whether it stays in it, the result
        const float span = memory.at(c) - y;
        float part = std::abs(span) < 1e-8f ? 0 : (x - y) / span;
        if (memory.at(place(7)) > 0) part = std::clamp(part, 0.f, 1.f);
        memory.set(place(8), memory.at(d) + (memory.at(place(6)) - memory.at(d)) * part);
        break;
    }
    case 9: memory.set(c, x * y); break;
    case 10: memory.set(c, x - y); break;
    case 11: memory.set(b, x * kDegrees); break;
    case 12: memory.set(b, std::cos(x)); break;
    case 13: memory.set(c, memory.get<3>(b) * axes_of(unit(memory.get<4>(a)))); break;
    }
}

}  // namespace

SwingFile read_sz_physics(const Bytes& file) {
    const Json root = Json::parse(file);
    SwingFile out;
    if (root.contains("rigs"))
        for (const Json& rig : root["rigs"]) out.rigs.push_back(read_rig(rig));
    SwingRules rules{.margin = number(root, "margin", 0), .radii = numbers_by_bone(root, "radii"), .margin_caps = numbers_by_bone(root, "margin_caps")};
    rules.segments = root.value("segments", false), rules.whole_thighs = root.value("whole_thighs", false), rules.back_angle_after = root.value("back_angle_after", false);
    rules.skirt_passes = std::clamp(int(number(root, "skirt_passes", 0)), 0, 16), rules.ring_stretch = number(root, "ring_stretch", 0);
    const float strength = number(root, "strength", 1);
    for (const Json& node : root.at("nodes")) out.chains.push_back(read_chain(node, strength)), out.chains.back().rules = rules;
    if (out.chains.empty() && out.rigs.empty()) throw std::runtime_error("it has no nodes");
    return out;
}

// 0 is the tail of a great ape, 2 the one of Daima.
static SwingChain make_tail(int kind) {
    constexpr float kStiffness[3][3]{{1, .5f, .25f}, {1, .7f, .45f}, {1, .3f, .2f}};
    SwingChain tail{.root = "TAIL1", .base{1, 1, 0, 1, .95f, .9f}, .tip = kind ? .05f : .6f, .gravity{0, -1, 0}, .only = "TAIL", .tail = true};
    if (kind == 2) tail.curves[SwingChain::kDamping] = {.36f, .56f};
    else tail.curves[SwingChain::kDamping] = {.45f, .5f};
    const auto& [root, near, far] = kStiffness[kind];
    for (int i = 0; i <= 100; ++i) {
        const float t = i / 100.f, slope = (far - root) * 2;  // a smooth curve through values at 0, a tenth and a half of the length
        const float from = t < .1f ? 0 : .1f, span = t < .1f ? .1f : .4f, u = std::min((t - from) / span, 1.f), u2 = u * u, u3 = u2 * u;
        const float a = t < .1f ? root : near, b = t < .1f ? near : far, slope_a = t < .1f ? 0 : slope, slope_b = t < .1f ? slope : 0;
        tail.curves[SwingChain::kStiffness].push_back((2 * u3 - 3 * u2 + 1) * a + (u3 - 2 * u2 + u) * span * slope_a + (3 * u2 - 2 * u3) * b + (u3 - u2) * span * slope_b);
        tail.curves[SwingChain::kLimitAngle].push_back(std::min(t * 562.5f, 56.25f));
    }
    return tail;
}

SwingFile read_tail_physics(const Bytes& file) {
    std::string text(file.begin(), file.end());
    for (char& c : text)
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    const auto has = [&](const char* word) { return text.contains(word); };
    // The original looks for these words anywhere in the file, and at nothing else in it.
    return {.chains = {make_tail(has("daima") ? 2 : has("ape") || has("oozaru") ? 0 : 1)}};
}

const SwingChain* known_tail(uint32_t form) {
    static const SwingChain tail = make_tail(1), daima = make_tail(2);
    return form == 234 ? &daima : form == 233 || form == 238 ? &tail : nullptr;
}

std::vector<Placed> place_bones(const std::vector<Placed>& local, const std::vector<SwingBone>& bones) {
    std::vector<Placed> out = local;
    for (size_t i = 0; i < out.size(); ++i)
        if (const int parent = bones[i].parent; parent >= 0) out[i] = {local[i].axes * out[parent].axes, local[i].place * out[parent].axes + out[parent].place};
    return out;
}

Swings::Swings(const SwingParts& parts, std::vector<SwingBone> bones) : bones_(std::move(bones)) {
    const auto find = [&](const std::string& name) {
        const auto bone = std::ranges::find(bones_, name, &SwingBone::name);
        return bone == bones_.end() ? -1 : int(bone - bones_.begin());
    };
    for (const BoneRig& is : parts.rigs) {
        Rig rig{&is, {}};
        for (const BoneRig::Bone& bone : is.bones)
            if (const int found = find(bone.name); found >= 0) rig.bones.push_back(size_t(found));
        if (!rig.bones.empty() && rig.bones.size() == is.bones.size()) rigs_.push_back(std::move(rig));
    }
    for (const SwingChain* const is : parts.chains) {
        Chain chain;
        chain.is = *is;
        std::vector<Node>& nodes = chain.nodes;
        std::vector<int> node_of(bones_.size(), -1);
        for (int i = find(is->root); i >= 0 && i < int(bones_.size()); ++i) {
            const SwingBone& bone = bones_[i];
            const int parent = nodes.empty() || bone.parent < 0 ? -1 : node_of[bone.parent];
            if ((!nodes.empty() && parent < 0) || !bone.name.starts_with(is->only) || std::ranges::find(is->without, bone.name) != is->without.end()) continue;
            node_of[i] = int(nodes.size());
            nodes.push_back({.bone = i, .parent = parent});
            if (parent < 0) continue;
            nodes.back().depth = nodes[parent].depth + 1, nodes.back().length = nodes[parent].length + size(bone.rest.place);
            ++nodes[parent].children;
        }
        for (int i = 0, end = int(nodes.size()); is->tip > 0 && i < end; ++i)
            if (!nodes[i].children) nodes.push_back({.parent = i, .depth = nodes[i].depth + 1, .length = nodes[i].length + is->tip}), ++nodes[i].children;
        if (nodes.size() < 2) continue;
        float longest = 0;
        int deepest = 0;
        for (const Node& node : nodes) longest = std::max(longest, node.length), deepest = std::max(deepest, node.depth);
        for (Node& node : nodes) {
            node.part = is->by_number ? float(node.depth + is->offset) / float(std::max(deepest + is->offset, 1)) : longest > 0 ? node.length / longest : 0;
            for (int i = 0; i < SwingChain::kCurves; ++i) {
                float& value = node.values[i] = is->base[i] * at(is->curves[i], node.part);
                if (i == SwingChain::kRadius) value = std::max(value, 0.f);
                else if (i == SwingChain::kLimitAngle) value *= is->strength;
                else if (value = std::clamp(value, 0.f, 1.f); i != SwingChain::kStiffness) value = 1 - (1 - value) * is->strength;
            }
            const std::string name = node.bone < 0 ? "" : bones_[node.bone].name;
            node.back = name.starts_with("SKT_BK") || name.starts_with("SKT_BL") || name.starts_with("SKT_BR");
            if (is->cloth || (!is->tail && node.depth < 2)) continue;
            const auto listed = [&](const std::map<std::string, float>& list, float without) {
                const auto found = list.find(name);
                return found == list.end() ? without : found->second;
            };
            float& radius = node.values[SwingChain::kRadius];
            if (!is->tail) radius += std::min(is->rules.margin, listed(is->rules.margin_caps, is->rules.margin));
            radius = std::max(radius, listed(is->rules.radii, 0));
        }
        for (const SwingLimit& limit : is->limits) {
            const Limit found{.is = limit, .on = find(limit.bone), .only = limit.only.empty() ? -1 : find(limit.only)};
            if (found.on >= 0 && (limit.only.empty() || found.only >= 0)) chain.limits.push_back(found);
        }
        if (is->wind && is->wind->random_time && !is->wind->curves.empty()) chain.started = float(std::rand() % 1000) / 1000 * is->wind->curves[0].length;
        chains_.push_back(std::move(chain));
    }
    cover_thighs();
    for (Chain& chain : chains_)
        if (chain.is.cloth) chain.sides.resize(chain.nodes.size() * chain.limits.size());
    find_neighbours();
}

// A limit along a thigh is made as long as the thigh for all skirts that have one there, as wide as the narrowest of them.
void Swings::cover_thighs() {
    const auto end_of = [&](int bone) {
        const auto child = std::ranges::find(bones_, bone, &SwingBone::parent);
        return child == bones_.end() ? Vec3{} : child->rest.place;
    };
    const auto all = [&](auto&& what) {
        for (Chain& chain : chains_)
            if (chain.is.cloth && chain.is.rules.whole_thighs)
                for (size_t i = 0, end = chain.limits.size(); i < end; ++i)  // `what` may add some
                    if (const Limit limit = chain.limits[i]; limit.is.kind == SwingLimit::kCapsule && limit.is.bone.starts_with("THIGH") && size(end_of(limit.on)) > 1e-4f) what(chain, limit);
    };
    std::map<int, float> thighs;
    all([&](Chain&, const Limit& limit) {
        const Vec3 along = limit.is.b - limit.is.a;
        if (size(along) > 1e-4f && std::abs(dot(unit(along), unit(end_of(limit.on)))) > .9f) thighs[limit.on] = std::min(thighs.try_emplace(limit.on, limit.is.radius).first->second, limit.is.radius);
    });
    std::map<std::pair<Chain*, int>, bool> covered;
    all([&](Chain& chain, const Limit& limit) {
        const auto thigh = thighs.find(limit.on);
        if (thigh != thighs.end() && !std::exchange(covered[{&chain, limit.on}], true))
            chain.limits.push_back({.is = {.kind = SwingLimit::kCapsule, .bone = limit.is.bone, .only = {}, .b = end_of(limit.on), .radius = thigh->second}, .on = limit.on});
    });
}

// The bones of a skirt that are as far down, SKT_..._01_2 and so on, stand in a ring: each one's neighbour is the next by its angle.
void Swings::find_neighbours() {
    std::vector<Placed> rest;
    for (const SwingBone& bone : bones_) rest.push_back(bone.rest);
    rest = place_bones(rest, bones_);
    const auto left = std::ranges::find(bones_, "THIGH_L", &SwingBone::name), right = std::ranges::find(bones_, "THIGH_R", &SwingBone::name);
    const float middle = left == bones_.end() || right == bones_.end() ? 0 : (rest[size_t(left - bones_.begin())].place[0] + rest[size_t(right - bones_.begin())].place[0]) / 2;
    struct Member {
        int down;
        float angle;
        size_t chain, node;
        Vec3 at;
    };
    std::vector<Member> members;
    for (size_t c = 0; c < chains_.size(); ++c)
        for (size_t n = 0; chains_[c].is.cloth && chains_[c].is.rules.ring_stretch > 0 && n < chains_[c].nodes.size(); ++n) {
            const int bone = chains_[c].nodes[n].bone;
            if (bone < 0) continue;
            const std::string& name = bones_[size_t(bone)].name;
            const size_t mark = name.find("_01_");
            int down = 0;
            if (!name.starts_with("SKT_") || mark == name.npos || std::from_chars(name.data() + mark + 4, name.data() + name.size(), down).ec != std::errc() || down < 2) continue;
            const Vec3 at = rest[size_t(bone)].place;
            members.push_back({down, std::atan2(at[0] - middle, at[2]), c, n, at});
        }
    std::ranges::sort(members, {}, [](const Member& m) { return std::pair(m.down, m.angle); });
    for (size_t first = 0, end; first < members.size(); first = end) {
        for (end = first; end < members.size() && members[end].down == members[first].down;) ++end;
        for (size_t i = first; end - first > 2 && i < end; ++i) {
            const Member &one = members[i], &next = members[i + 1 < end ? i + 1 : first];
            neighbours_.push_back({one.chain, one.node, next.chain, next.node, size(one.at - next.at)});
        }
    }
}

void Swings::move(std::vector<Placed>& local, const Placed* model, int action) {
    for (const Rig& rig : rigs_) run(rig, local);
    if (model && !chains_.empty()) {
        const std::vector<Placed> pose = place_bones(local, bones_);
        time_ += 1 / 60.f;
        if (action == kGround && action_ != kGround && action_ != -1) returning_ = 12;
        action_ = action;
        Placed now = *model;
        for (Vec3& axis : now.axes) axis = unit(axis);
        std::vector<Placed> moved = local;
        for (Chain& chain : chains_) {  // one may hang on another
            const std::vector<Placed> places = place_bones(moved, bones_);
            step(chain, places, now, action);
            apply(chain, places, moved);
        }
        hold_neighbours();
        for (Chain& chain : chains_) {
            if (!returning_ || !chain.is.cloth) continue;
            for (Node& node : chain.nodes) {
                if (node.parent < 0) continue;
                node.now = node.now + (node.pose - node.now) * (1 / float(returning_));
                keep_length(chain.nodes, node);
                node.before = node.now;
            }
            std::ranges::fill(chain.sides, Side{});
        }
        returning_ = std::max(returning_ - 1, 0);
        const bool sound = is_finite(now.place) && std::ranges::all_of(now.axes, is_finite);
        model_ = sound ? std::optional(now) : std::nullopt, body_ = pose[0].place;
    }
    for (const Chain& chain : chains_) apply(chain, place_bones(local, bones_), local);
}
// Does the steps of a rig. A bone is (its number), a control (-1 - its number).
void Swings::run(const Rig& rig, std::vector<Placed>& local) const {
    using Transform = BoneRig::Transform;
    std::vector<Placed> pose = place_bones(local, bones_);
    std::vector<Transform> controls = rig.is->controls;
    RigMemory memory(rig.is->memory);
    const std::vector<BoneRig::Bone>& bones = rig.is->bones;
    const auto where = [&](size_t bone) { return bones[bone].offset * pose[rig.bones[bone]] * kToRig; };
    const auto put = [&](size_t bone, const Placed& to) {  // all that hangs on it goes with it
        const size_t at = rig.bones[bone];
        const auto back = inverse(bones[bone].offset);
        const auto above = bones_[at].parent < 0 ? std::optional(Placed()) : inverse(pose[size_t(bones_[at].parent)]);
        if (!back || !above) return;
        const Placed now = *back * to * kFromRig;
        if (!is_finite(now.place) || !std::ranges::all_of(now.axes, is_finite)) return;
        std::vector<char> moved(pose.size());
        pose[at] = now, local[at] = now * *above, moved[at] = 1;
        for (size_t i = at + 1; i < pose.size(); ++i)
            if (const int parent = bones_[i].parent; parent >= 0 && moved[size_t(parent)]) pose[i] = local[i] * pose[size_t(parent)], moved[i] = 1;
    };
    for (const std::vector<float>& step : rig.is->steps) {
        const auto value = [&](size_t i) { return i < step.size() ? step[i] : 0; };
        const auto place = [&](size_t i) { return place_in(step, i); };
        const bool control = value(1) < 0;
        const size_t which = size_t(control ? -value(1) - 1 : value(1));
        switch (int(value(0))) {
        case 0: {  // copies: to, from, how many
            if (!memory.has(place(1), place(3)) || !memory.has(place(2), place(3))) break;
            std::vector<float> copy;
            for (size_t i = 0; i < place(3); ++i) copy.push_back(memory.at(place(2) + i));
            for (size_t i = 0; i < copy.size(); ++i) memory.set(place(1) + i, copy[i]);
            break;
        }
        case 1: {  // reads: which, in the space of the model (or beside its parent), at rest (or now), to
            if (which >= (control ? controls.size() : bones.size()) || !memory.has(place(4), 10)) break;
            if (control) {
                memory.set(place(4), controls[which]);
                break;
            }
            const auto above = bones[which].parent < 0 ? std::nullopt : inverse(where(size_t(bones[which].parent)));
            const bool rest = value(3) > 0, whole = value(2) > 0;
            memory.set(place(4), rest && !whole ? bones[which].rest : transform_of(rest ? bones[which].offset * kToRig : whole || !above ? where(which) : where(which) * *above));
            break;
        }
        case 2: {  // writes: which, in the space of the model, from, how much of it (a place in the memory), only the turn
            const float part = std::clamp(memory.at(place(4)), 0.f, 1.f);
            const bool turn_only = value(5) > 0;
            if (part < 1e-6f || which >= (control ? controls.size() : bones.size()) || !memory.has(place(3), turn_only ? 4 : 10)) break;
            const Transform to = memory.get<10>(place(3));
            const bool beside = value(2) <= 0 && !control && bones[which].parent >= 0;
            const Placed parent = beside ? where(size_t(bones[which].parent)) : Placed();
            Transform now = to;
            if (control) {
                if (turn_only) now = controls[which];
            } else {
                const auto above = inverse(parent);
                if (!above) break;
                now = transform_of(where(which) * *above);
                for (size_t i = 4; !turn_only && i < 10; ++i) now[i] = std::lerp(now[i], to[i], part);
            }
            if (!control || turn_only) {
                const Quat aim = unit(Quat{to[0], to[1], to[2], to[3]}), turn = part < .999999f ? between(unit(Quat{now[0], now[1], now[2], now[3]}), aim, part) : aim;
                std::ranges::copy(turn, now.begin());
            }
            if (control) controls[which] = now;
            else put(which, placed(now) * parent);
            break;
        }
        case 3: calculate(step, memory); break;
        case 4:  // back to how it rests on its parent
            if (!control && which < bones.size()) put(which, placed(bones[which].rest) * (bones[which].parent < 0 ? Placed() : where(size_t(bones[which].parent))));
            break;
        }
    }
}

void Swings::keep_length(const std::vector<Node>& nodes, Node& node) {
    const Node& parent = nodes[size_t(node.parent)];
    node.now = parent.now + unit(node.now - parent.now) * size(node.pose - parent.pose);
}

// `target`: where the bone would be if it did not swing.
void Swings::keep_out(Chain& chain, size_t index, const Vec3& target) {
    Node& node = chain.nodes[index];
    Vec3& x = node.now;
    const float radius = node.values[SwingChain::kRadius];
    for (size_t i = 0; i < chain.limits.size(); ++i) {
        const Limit& limit = chain.limits[i];
        const auto& [a, b] = limit.places;
        if (limit.only >= 0 && limit.only != node.bone) continue;
        if (limit.is.kind == SwingLimit::kPlane) {
            if (const float over = dot(x - a, b); over < radius) x = x + b * (radius - over);
            continue;
        }
        const Vec3 centre = limit.is.kind == SwingLimit::kSphere ? a : nearest(a, b, x), out = x - centre;
        const float away = size(out), least = limit.is.inside ? limit.is.radius - radius : limit.is.radius + radius;
        if (away <= 1e-7f) continue;
        // Cloth that went through a leg goes back to its own side, if the movement does not want it inside.
        if (const Side* const side = chain.is.cloth && !limit.is.inside ? &chain.sides[index * chain.limits.size() + i] : nullptr; side && side->known && away < least * 3) {
            const Vec3 own = unit(side->at * limit.axes);
            if (size(target - (limit.is.kind == SwingLimit::kSphere ? a : nearest(a, b, target))) >= least && dot(out * (1 / away), own) < -.2f) {
                x = centre + own * least;
                continue;
            }
        }
        if (limit.is.inside ? away > least : away < least) x = centre + out * (least / away);
    }
}

void Swings::remember_sides(Chain& chain, size_t index) {
    const Node& node = chain.nodes[index];
    for (size_t i = 0; i < chain.limits.size(); ++i) {
        const Limit& limit = chain.limits[i];
        if (limit.is.kind == SwingLimit::kPlane || limit.is.inside || (limit.only >= 0 && limit.only != node.bone)) continue;
        const Vec3 out = node.now - (limit.is.kind == SwingLimit::kSphere ? limit.places[0] : nearest(limit.places[0], limit.places[1], node.now));
        const float away = size(out);
        if (away < 1e-7f) continue;
        const Vec3 now = out * (1 / away);
        Side& side = chain.sides[index * chain.limits.size() + i];
        if (side.known && away < (limit.is.radius + node.values[SwingChain::kRadius]) * 3 && dot(now, unit(side.at * limit.axes)) < -.2f && ++side.wrong < 20) continue;
        side = {.at = now * turned_round(limit.axes), .known = true};
    }
}

void Swings::keep_middle_out(const Chain& chain, Node& node) {
    const Vec3 middle = (chain.nodes[size_t(node.parent)].now + node.now) * .5f;
    Vec3 x = middle;
    for (const Limit& limit : chain.limits) {
        if (limit.is.kind != SwingLimit::kCapsule) continue;
        const Vec3 centre = nearest(limit.places[0], limit.places[1], x);
        const float away = size(x - centre), least = limit.is.radius + node.values[SwingChain::kRadius];
        if (away > 1e-7f && away < least) x = centre + (x - centre) * (least / away);
    }
    const float shift = size(x - middle);
    if (shift <= 1e-7f) return;
    node.now = node.now + (x - middle) * std::min(1.f, .01f / shift);
    keep_length(chain.nodes, node);
}

// How far the wind moves a bone in this step, to the side of the model.
float Swings::wind(const Chain& chain, const Node& node, int action) const {
    if (!chain.is.wind || chain.is.wind->curves.empty()) return 0;
    const SwingWind& is = *chain.is.wind;
    const float speed = action == kCharge ? is.charge_speed : is.speed;
    if (!(speed > 0)) return 0;
    const SwingWind::Curve* curve = &is.curves[0];
    for (const SwingWind::Curve& other : is.curves)
        if (other.key <= speed + .01f) curve = &other;
    const float turns = (time_ + chain.started) / curve->length - (is.snake ? node.part / 2 : 0), whole = std::floor(turns);
    const float value = at(curve->samples, turns - whole) * speed * is.scale / 100;
    return int64_t(whole) % 2 ? -value : value;  // there and back
}

void Swings::step(Chain& chain, const std::vector<Placed>& pose, const Placed& model, int action) {
    const SwingChain& is = chain.is;
    std::vector<Node>& nodes = chain.nodes;
    for (Node& node : nodes) {
        if (node.bone >= 0) {
            node.pose = pose[size_t(node.bone)].place;
            continue;
        }
        // Behind the tip: on in the direction of the last bone, or along the bone if it has none.
        const Node& last = nodes[size_t(node.parent)];
        Vec3 on = last.parent < 0 ? Vec3{} : unit(last.pose - nodes[size_t(last.parent)].pose);
        if (size(on) < .5f) on = unit(pose[size_t(last.bone)].axes[0]);
        node.pose = last.pose + on * is.tip;
    }
    const bool sound = std::ranges::all_of(nodes, [](const Node& n) { return is_finite(n.pose) && is_finite(n.now); }) && is_finite(model.place) && std::ranges::all_of(model.axes, is_finite);
    if (!model_ || !sound) {
        for (Node& node : nodes) node.now = node.before = node.pose;
        std::ranges::fill(chain.sides, Side{});
        return;
    }
    // Where the model's last space is in its new one. What is too far for one step is a cut to another place, not a movement.
    const Axes back = turned_round(model.axes);
    Axes turned = model_->axes * back;
    Vec3 moved = (model_->place - model.place) * back;
    if (size(moved) > is.jump) moved = {};
    if (std::acos(std::clamp((turned[0][0] + turned[1][1] + turned[2][2] - 1) / 2, -1.f, 1.f)) * kDegrees > is.turn) turned = Placed().axes;
    if (const Vec3 body = body_ ? pose[0].place - *body_ : Vec3{}; is.tail && is_finite(body) && size(body) > 1e-6f) {  // a tail goes with the body
        for (Node& node : nodes)
            if (node.parent >= 0) node.now = node.now + body, node.before = node.before + body;
        if (size(body) <= is.jump) moved = moved - body;
    }
    const Vec3 gravity = is.gravity * back * kGravity;
    for (Limit& limit : chain.limits) {
        const Placed& on = pose[size_t(limit.on)];
        limit.axes = on.axes;
        limit.places = {limit.is.a * on.axes + on.place, limit.is.kind == SwingLimit::kPlane ? unit(limit.is.b * on.axes) : limit.is.b * on.axes + on.place};
    }
    for (size_t i = 0; i < nodes.size(); ++i) {
        Node& node = nodes[i];
        if (node.parent < 0) {
            node.before = node.now, node.now = node.pose;
            continue;
        }
        const Node& parent = nodes[size_t(node.parent)];
        const auto& values = node.values;
        const Vec3 old = node.now, bone = node.pose - parent.pose, target = parent.now + bone;
        Vec3& x = node.now;
        x = x + (x - node.before) * (1 - values[SwingChain::kDamping]) + (old * turned - old) * (1 - values[SwingChain::kWorldTurn]) + moved * (1 - values[SwingChain::kWorldPlace]) + gravity;
        node.before = old;
        x[0] += wind(chain, node, action);
        x = x + (target - x) * values[SwingChain::kStiffness];
        const bool stopped = !is.tail || node.depth >= is.stopped_from, later = is.cloth && is.rules.whole_thighs && !(is.rules.back_angle_after && node.back);
        if (stopped && !later) keep_out(chain, i, target);
        if (const float most = values[SwingChain::kLimitAngle] / kDegrees; most > 0) {
            const Vec3 now = x - parent.now;
            x = parent.now + unit(bone) * turn(unit(bone), unit(now), most) * size(now);
        }
        if (stopped && later) keep_out(chain, i, target);
        keep_length(nodes, node);
        for (int pass = 0; is.cloth && pass < is.rules.skirt_passes; ++pass) keep_out(chain, i, target), keep_length(nodes, node);
        if (is.rules.segments && !is.cloth && !is.tail && node.depth > 2) keep_middle_out(chain, node);
        if (is.cloth && is_finite(x)) remember_sides(chain, i);
    }
}

void Swings::hold_neighbours() {
    for (int pass = 0; !neighbours_.empty() && pass < 2; ++pass) {
        for (const Neighbours& pair : neighbours_) {
            Vec3 &a = chains_[pair.chain].nodes[pair.node].now, &b = chains_[pair.other_chain].nodes[pair.other_node].now;
            const Vec3 between = b - a;
            const float now = size(between), most = pair.rest * chains_[pair.chain].is.rules.ring_stretch;
            if (now <= most || now < 1e-6f) continue;
            const Vec3 half = between * ((now - most) / 2 / now);
            a = a + half, b = b - half;
        }
        for (Chain& chain : chains_)
            for (Node& node : chain.nodes) {
                if (!chain.is.cloth || node.parent < 0) continue;
                keep_length(chain.nodes, node);
                for (const Limit& limit : chain.limits) {
                    if (limit.is.kind != SwingLimit::kCapsule || (limit.only >= 0 && limit.only != node.bone)) continue;
                    const Vec3 centre = nearest(limit.places[0], limit.places[1], node.now);
                    const float away = size(node.now - centre), least = limit.is.radius + node.values[SwingChain::kRadius];
                    if (away > 1e-7f && away < least) node.now = centre + (node.now - centre) * (least / away);
                }
                keep_length(chain.nodes, node);
            }
    }
}

void Swings::apply(const Chain& chain, const std::vector<Placed>& pose, std::vector<Placed>& local) const {
    const std::vector<Node>& nodes = chain.nodes;
    std::vector<Placed> now;
    for (const Node& node : nodes) {
        if (node.bone < 0) break;
        now.push_back({pose[size_t(node.bone)].axes, node.parent < 0 ? node.pose : node.now});
    }
    for (const Node& node : nodes)
        if (node.parent >= 0 && nodes[size_t(node.parent)].children == 1) {
            const Node& parent = nodes[size_t(node.parent)];
            Axes& axes = now[size_t(node.parent)].axes;
            axes = axes * turn(unit(node.pose - parent.pose), unit(node.now - parent.now));
        }
    for (size_t i = 0; i < now.size(); ++i) {
        const Node& node = nodes[i];
        const int above = bones_[size_t(node.bone)].parent;
        const Placed parent = node.parent >= 0 ? now[size_t(node.parent)] : above >= 0 ? pose[size_t(above)] : Placed();
        const auto back = inverse(parent.axes);
        if (back && is_finite(now[i].place)) local[size_t(node.bone)] = {now[i].axes * *back, (now[i].place - parent.place) * *back};
    }
}

}  // namespace rb2::modloader
