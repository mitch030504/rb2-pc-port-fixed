#include "spring_bones.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

#include "third_party/nlohmann/json.hpp"

namespace rb2::modloader {
namespace {

using Json = nlohmann::json;

constexpr float kGravity = 1.f / 7200;  // half a sixtieth of a second, squared
constexpr float kDegrees = 180 / std::numbers::pi_v<float>;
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

SwingChain read_chain(const Json& from, std::vector<std::string>& ignored) {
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
    chain.tail = from.value("tail", false);
    if (chain.tail) {
        chain.strength = std::clamp(number(from, "strength", 1), .05f, 1.f);
        chain.stopped_from = int(number(from, "collide_from_depth", 0));
    }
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
    for (const char* name : {"wind", "snake"})
        if (from.contains(name) && std::ranges::find(ignored, name) == ignored.end()) ignored.push_back(name);
    return chain;
}

// Between plain samples from the root to the tip.
float at(const std::vector<float>& curve, float part) {
    if (curve.empty()) return 1;
    const float where = std::clamp(part, 0.f, 1.f) * float(curve.size() - 1);
    const size_t first = size_t(where);
    return first + 1 < curve.size() ? std::lerp(curve[first], curve[first + 1], where - float(first)) : curve.back();
}

}  // namespace

SwingFile read_sz_physics(const Bytes& file) {
    const Json root = Json::parse(file);
    SwingFile out;
    if (root.contains("rigs") && !root["rigs"].empty()) out.ignored.push_back("rigs");
    for (const Json& node : root.at("nodes")) out.chains.push_back(read_chain(node, out.ignored));
    if (out.chains.empty() && out.ignored.empty()) throw std::runtime_error("it has no nodes");
    return out;
}

SwingFile read_tail_physics(const Bytes& file) {
    std::string text(file.begin(), file.end());
    for (char& c : text)
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    const auto has = [&](const char* word) { return text.contains(word); };
    // The original looks for these words anywhere in the file, and at nothing else in it.
    const int kind = has("daima") ? 2 : has("ape") || has("oozaru") ? 0 : 1;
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
    return {.chains = {std::move(tail)}};
}

std::vector<Placed> place_bones(const std::vector<Placed>& local, const std::vector<SwingBone>& bones) {
    std::vector<Placed> out = local;
    for (size_t i = 0; i < out.size(); ++i)
        if (const int parent = bones[i].parent; parent >= 0) out[i] = {local[i].axes * out[parent].axes, local[i].place * out[parent].axes + out[parent].place};
    return out;
}

Swing::Swing(const SwingChain& chain, const std::vector<SwingBone>& bones) : chain_(chain) {
    const auto find = [&](const std::string& name) {
        const auto bone = std::ranges::find(bones, name, &SwingBone::name);
        return bone == bones.end() ? -1 : int(bone - bones.begin());
    };
    for (const SwingBone& bone : bones) parents_.push_back(bone.parent);
    std::vector<int> node_of(bones.size(), -1);
    for (int i = find(chain.root); i >= 0 && i < int(bones.size()); ++i) {
        const SwingBone& bone = bones[i];
        const int parent = nodes_.empty() ? -1 : bone.parent < 0 ? -1 : node_of[bone.parent];
        if ((!nodes_.empty() && parent < 0) || !bone.name.starts_with(chain.only) || std::ranges::find(chain.without, bone.name) != chain.without.end()) continue;
        node_of[i] = int(nodes_.size());
        nodes_.push_back({.bone = i, .parent = parent});
        if (parent < 0) continue;
        nodes_.back().depth = nodes_[parent].depth + 1, nodes_.back().length = nodes_[parent].length + bone.length;
        ++nodes_[parent].children;
    }
    for (int i = 0, end = int(nodes_.size()); chain.tip > 0 && i < end; ++i)
        if (!nodes_[i].children) nodes_.push_back({.parent = i, .depth = nodes_[i].depth + 1, .length = nodes_[i].length + chain.tip}), ++nodes_[i].children;
    float longest = 0;
    int deepest = 0;
    for (const Node& node : nodes_) longest = std::max(longest, node.length), deepest = std::max(deepest, node.depth);
    for (Node& node : nodes_) {
        const float part = chain.by_number ? float(node.depth + chain.offset) / float(std::max(deepest + chain.offset, 1)) : longest > 0 ? node.length / longest : 0;
        for (int i = 0; i < SwingChain::kCurves; ++i) {
            float& value = node.values[i] = chain.base[i] * at(chain.curves[i], part);
            if (i == SwingChain::kRadius) value = std::max(value, 0.f);
            else if (i == SwingChain::kLimitAngle) value *= chain.strength;
            else if (value = std::clamp(value, 0.f, 1.f); i != SwingChain::kStiffness) value = 1 - (1 - value) * chain.strength;
        }
    }
    for (const SwingLimit& limit : chain.limits) {
        const Limit found{limit, find(limit.bone), limit.only.empty() ? -1 : find(limit.only)};
        if (found.on >= 0 && (limit.only.empty() || found.only >= 0)) limits_.push_back(found);
    }
}

void Swing::step(const std::vector<Placed>& pose, Placed model) {
    for (Vec3& axis : model.axes) axis = unit(axis);
    for (Node& node : nodes_) {
        if (node.bone >= 0) {
            node.pose = pose[node.bone].place;
            continue;
        }
        // Behind the tip: on in the direction of the last bone, or along the bone if it has none.
        const Node& last = nodes_[node.parent];
        Vec3 on = last.parent < 0 ? Vec3{} : unit(last.pose - nodes_[last.parent].pose);
        if (size(on) < .5f) on = unit(pose[last.bone].axes[0]);
        node.pose = last.pose + on * chain_.tip;
    }
    const bool sound = std::ranges::all_of(nodes_, [](const Node& n) { return is_finite(n.pose) && is_finite(n.now); }) && is_finite(model.place) && std::ranges::all_of(model.axes, is_finite);
    if (!model_ || !sound) {
        for (Node& node : nodes_) node.now = node.before = node.pose;
        model_ = sound ? std::optional(model) : std::nullopt;
        return;
    }
    // Where the model's last space is in its new one. What is too far for one step is a cut to another place, not a movement.
    const Axes back = turned_round(model.axes);
    Axes turned = model_->axes * back;
    Vec3 moved = (model_->place - model.place) * back;
    if (size(moved) > chain_.jump) moved = {};
    if (std::acos(std::clamp((turned[0][0] + turned[1][1] + turned[2][2] - 1) / 2, -1.f, 1.f)) * kDegrees > chain_.turn) turned = Placed().axes;
    model_ = model;
    const Vec3 gravity = chain_.gravity * back * kGravity;
    std::vector<std::array<Vec3, 2>> places;
    for (const Limit& limit : limits_) {
        const Placed& on = pose[limit.on];
        places.push_back({limit.is.a * on.axes + on.place, limit.is.kind == SwingLimit::kPlane ? unit(limit.is.b * on.axes) : limit.is.b * on.axes + on.place});
    }
    for (Node& node : nodes_) {
        if (node.parent < 0) {
            node.before = node.now, node.now = node.pose;
            continue;
        }
        const Node& parent = nodes_[node.parent];
        const auto& values = node.values;
        const Vec3 old = node.now, bone = node.pose - parent.pose;
        Vec3& x = node.now;
        x = x + (x - node.before) * (1 - values[SwingChain::kDamping]) + (old * turned - old) * (1 - values[SwingChain::kWorldTurn]) + moved * (1 - values[SwingChain::kWorldPlace]) + gravity;
        node.before = old;
        x = x + (parent.now + bone - x) * values[SwingChain::kStiffness];
        for (size_t i = 0; i < limits_.size() && !(chain_.tail && node.depth < chain_.stopped_from); ++i) {
            const Limit& limit = limits_[i];
            if (limit.only >= 0 && limit.only != node.bone) continue;
            const float radius = values[SwingChain::kRadius];
            if (limit.is.kind == SwingLimit::kPlane) {
                if (const float over = dot(x - places[i][0], places[i][1]); over < radius) x = x + places[i][1] * (radius - over);
                continue;
            }
            const Vec3 centre = limit.is.kind == SwingLimit::kSphere ? places[i][0] : nearest(places[i][0], places[i][1], x);
            const float away = size(x - centre), least = limit.is.inside ? limit.is.radius - radius : limit.is.radius + radius;
            if (away > 1e-7f && (limit.is.inside ? away > least : away < least)) x = centre + (x - centre) * (least / away);
        }
        if (const float most = values[SwingChain::kLimitAngle] / kDegrees; most > 0) {
            const Vec3 now = x - parent.now;
            x = parent.now + unit(bone) * turn(unit(bone), unit(now), most) * size(now);
        }
        x = parent.now + unit(x - parent.now) * size(bone);
    }
}

void Swing::apply(const std::vector<Placed>& pose, std::vector<Placed>& local) const {
    std::vector<Placed> now;
    for (const Node& node : nodes_) {
        if (node.bone < 0) break;
        now.push_back({pose[node.bone].axes, node.parent < 0 ? node.pose : node.now});
    }
    for (const Node& node : nodes_)
        if (node.parent >= 0 && nodes_[node.parent].children == 1) {
            const Node& parent = nodes_[node.parent];
            now[node.parent].axes = now[node.parent].axes * turn(unit(node.pose - parent.pose), unit(node.now - parent.now));
        }
    for (size_t i = 0; i < now.size(); ++i) {
        const Node& node = nodes_[i];
        const int above = parents_[node.bone];
        const Placed parent = node.parent >= 0 ? now[node.parent] : above >= 0 ? pose[above] : Placed();
        const auto back = inverse(parent.axes);
        if (back && is_finite(now[i].place)) local[node.bone] = {now[i].axes * *back, (now[i].place - parent.place) * *back};
    }
}

}  // namespace rb2::modloader
