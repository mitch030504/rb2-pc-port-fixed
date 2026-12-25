#include "face_shapes.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "little_reader.h"

namespace rb2::modloader {
namespace {

float dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vec3 cross(const Vec3& a, const Vec3& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
float part(float value) { return value >= 0 ? std::min(value, 1.f) : 0; }  // also for what is no number

// What `bone` is, seen from `other`: bone * inverse(other).
Placed seen_from(const Placed& bone, const Placed& other) {
    const Vec3 columns[] = {cross(other.axes[1], other.axes[2]), cross(other.axes[2], other.axes[0]), cross(other.axes[0], other.axes[1])};
    const float size = dot(other.axes[0], columns[0]);
    Placed out;
    if (std::abs(size) < 1e-12f) return out;
    const auto turn = [&](const Vec3& v) { return Vec3{dot(v, columns[0]) / size, dot(v, columns[1]) / size, dot(v, columns[2]) / size}; };
    for (size_t i = 0; i < 3; ++i) out.axes[i] = turn(bone.axes[i]);
    out.place = turn({bone.place[0] - other.place[0], bone.place[1] - other.place[1], bone.place[2] - other.place[2]});
    return out;
}

// Angle in degrees, then how far down and up.
Vec3 away_from_rest(const Placed& now, const Placed& rest) {
    float same = 0;
    for (size_t i = 0; i < 3; ++i)
        if (const float length = std::sqrt(dot(now.axes[i], now.axes[i]) * dot(rest.axes[i], rest.axes[i])); length > 0) same += dot(now.axes[i], rest.axes[i]) / length;
    const float up = now.place[1] - rest.place[1];
    return {std::acos(std::clamp((same - 1) / 2, -1.f, 1.f)) * 180 / std::numbers::pi_v<float>, -up, up};
}

}  // namespace

std::vector<float> FaceShapes::show(std::span<const Placed> bones, uint32_t eye, uint32_t mouth, std::vector<float>& kept, const Play& play) const {
    std::vector<Vec3> away;
    for (const Measure& m : measures) {
        if (m.bone >= bones.size()) away.push_back({});
        else away.push_back(away_from_rest(m.beside < bones.size() ? seen_from(bones[m.bone], bones[m.beside]) : bones[m.bone], m.rest));
    }
    kept.resize(count);
    std::vector<float> now(count);
    const Mouth* const said = mouths.empty() ? nullptr : &mouths[std::min<size_t>(mouth, mouths.size() - 1)];
    if (!eyes.empty()) {
        const Eyes& seen = eyes[std::min<size_t>(eye, eyes.size() - 1)];
        if (seen.shape != kNone) now[seen.shape] = 1;
        if (lips != kNone && said->width > 0) {
            const float far = part(std::abs(away[lips][2] - said->middle) / said->width);
            if (said->between[0] != kNone) now[said->between[0]] += (1 - far) * .75f;
            if (said->between[1] != kNone) now[said->between[1]] += far * .75f;
        } else if (said->shape != kNone) {
            now[said->shape] = .75f;
        }
        for (size_t i = 0; i < count; ++i) now[i] = kept[i] += (now[i] - kept[i]) * .3f;
        // The bones can close the eyes as well.
        const auto closed = [&](size_t lid) {
            const float open = seen.lids[lid], way = seen.lids[lid + 2] - open;
            return way < .004f ? 0 : part((away[lids[lid]][0] - open) / way);
        };
        const float shut = std::min(closed(0), closed(1));
        if (seen.shape != kNone) now[seen.shape] *= 1 - shut;
        now[blink] = std::max(now[blink], shut);
    }
    if (play.track >= 0) {
        const Track& track = tracks[size_t(play.track)];
        const float* weight = track.weights.data() + std::min(play.frame, track.frames - 1) * track.shapes.size();
        for (const uint16_t shape : track.shapes) now[shape] = kept[shape] = *weight++;
    }
    for (const Rule& rule : rules) {
        const auto value = [&](size_t i) {
            const float by = away[rule.measures[i]][rule.kind];
            return part(rule.kind == 2 && lips == kNone && said && said->width > 0 ? std::abs(by - said->middle) / said->width : by / rule.full[i]);
        };
        const float first = value(0), second = value(1);
        now[rule.shape] = std::max(now[rule.shape], rule.how == Rule::kDifference ? first - second : rule.how == Rule::kLesser ? std::min(first, second) : first);
    }
    return now;
}

std::array<float, 6> FaceShapes::look(std::span<const Placed> bones, uint32_t eye, uint32_t mouth, Play& play, const std::optional<Vec3>& at) const {
    std::array<float, 6> out = looks[std::min<size_t>(eye, eyes.size() - 1) * mouths.size() + std::min<size_t>(mouth, mouths.size() - 1)];
    if (play.track >= 0)
        if (const Track& track = tracks[size_t(play.track)]; !track.looks.empty()) out = track.looks[std::min(play.frame, track.frames - 1)];
    if (!follow) return out;

    std::array<float, 2> goal{};
    if (at && follow->head < bones.size()) {
        const Placed& head = bones[follow->head];
        const Vec3 way{(*at)[0] - head.place[0], (*at)[1] - head.place[1], (*at)[2] - head.place[2]};
        Vec3 seen{};  // beside, above and before the face
        for (size_t i = 0; i < 3; ++i) {
            Vec3 axis{};
            for (size_t row = 0; row < 3; ++row)
                for (size_t n = 0; n < 3; ++n) axis[n] += follow->axes[row][i] * head.axes[row][n];
            if (const float length = std::sqrt(dot(axis, axis)); length > 1e-6f) seen[i] = dot(axis, way) / length;
        }
        constexpr float kDegrees = 180 / std::numbers::pi_v<float>, kBehind = 110;
        const float side = std::atan2(seen[0], seen[2]) * kDegrees, up = std::atan2(seen[1], std::hypot(seen[0], seen[2])) * kDegrees;
        const auto part_of = [](float angle, float most) { return most != 0 ? std::clamp(angle / most, -1.f, 1.f) : 0; };
        if (std::abs(side) < kBehind) goal = {part_of(side, follow->most[0]), part_of(up, follow->most[1])};
    }
    for (size_t i = 0; i < 2; ++i) play.turned[i] += (goal[i] - play.turned[i]) * .2f;
    const float c = std::cos(follow->roll / 180 * std::numbers::pi_v<float>), s = std::sin(follow->roll / 180 * std::numbers::pi_v<float>);
    const float x = (c * play.turned[0] - s * play.turned[1]) * follow->amount, y = (c * play.turned[1] + s * play.turned[0]) * follow->amount;
    for (size_t eye_bone = 0; eye_bone < 2; ++eye_bone) {
        const Measure& m = measures[follow->measures[eye_bone]];
        if (m.bone >= bones.size()) continue;
        const Placed now = m.beside < bones.size() ? seen_from(bones[m.bone], bones[m.beside]) : bones[m.bone];
        const auto front = [&](size_t n) { return (now.axes[2][n] - m.rest.axes[2][n]) * follow->reach + now.place[n] - m.rest.place[n]; };
        const float across = front(0) + x, above = front(1) + y;
        for (size_t i = 0; i < 2; ++i)
            out[2 + eye_bone * 2 + i] += (follow->to_picture[eye_bone * 4 + i * 2] * across + follow->to_picture[eye_bone * 4 + i * 2 + 1] * above) / std::max(out[i], .05f);
    }
    return out;
}

std::array<float, 2> FaceShapes::look_at(const EyePicture& picture, const std::array<float, 6>& look, std::array<float, 2> from) {
    for (size_t i = 0; i < 2; ++i) {
        from[i] = (from[i] - picture.centre[i]) / std::max(look[i], .05f) + picture.centre[i] - look[(picture.second ? 4 : 2) + i];
        if (picture.clamped) from[i] = std::clamp(from[i], 0.f, 1.f);
    }
    return from;
}

FaceShapes read_face_shapes(const Bytes& file) {
    LittleReader in(file);
    if (in.text(4) != "SZFC") throw std::runtime_error("it is not an .szface");
    const uint32_t version = in.take<uint32_t>();
    if (version < 1 || version > 4) throw std::runtime_error("it has version " + std::to_string(version) + ", not 1 to 4");
    FaceShapes face;
    const auto one_of = [&](size_t count, const char* what, bool or_none = false) {
        const uint16_t number = in.take<uint16_t>();
        if (number >= count && !(or_none && number == FaceShapes::kNone)) throw std::runtime_error(std::string("it needs a ") + what + " that is not there");
        return number;
    };
    const auto shape = [&](bool or_none = false) { return one_of(face.count, "shape", or_none); };
    const auto measure = [&] { return one_of(face.measures.size(), "measure"); };

    face.count = in.count(4096, 2);
    for (size_t i = 0; i < face.count; ++i) in.text(in.take<uint16_t>());  // its name
    for (uint32_t left = in.count(4096, 68); left; --left) {
        FaceShapes::Measure& m = face.measures.emplace_back();
        m.bone = in.take<uint16_t>(), m.beside = in.take<uint16_t>();
        for (size_t row = 0; row < 4; ++row)
            for (size_t i = 0; i < 4; ++i)
                if (const float number = in.number(); i < 3) (row < 3 ? m.rest.axes[row] : m.rest.place)[i] = number;
    }
    for (uint32_t left = in.count(65536, version > 1 ? 16 : 12); left; --left) {
        FaceShapes::Rule& rule = face.rules.emplace_back();
        rule.shape = shape(), rule.how = in.take<uint8_t>(), rule.kind = in.take<uint8_t>();
        if (rule.kind > 2) throw std::runtime_error("it has a rule of an unknown kind");
        rule.measures[0] = measure(), rule.measures[1] = measure();
        rule.full[0] = in.number(), rule.full[1] = version > 1 ? in.number() : rule.full[0];
    }
    for (uint32_t left = in.count(256, 20); left; --left) {
        FaceShapes::Vertices& vertices = face.vertices.emplace_back();
        const uint32_t base = in.take<uint32_t>();
        vertices.count = in.take<uint32_t>(), vertices.stride = in.take<uint32_t>(), vertices.at = base + in.take<uint32_t>();
        if (vertices.at < base || vertices.stride < 12) throw std::runtime_error("it has vertices outside the model");
        for (uint32_t moves = in.count(~0u, 20); moves; --moves) {
            FaceShapes::Move& move = vertices.moves.emplace_back();
            move.vertex = in.take<uint32_t>(), move.shape = shape();
            in.take<uint16_t>();
            for (float& number : move.by) number = in.number();
            if (move.vertex >= vertices.count) throw std::runtime_error("it moves a vertex that is not there");
        }
        std::ranges::stable_sort(vertices.moves, {}, &FaceShapes::Move::vertex);
    }
    if (version < 3) return face;

    if (in.text(4) != "EXPR") throw std::runtime_error("its part with the expressions is missing");
    for (uint32_t left = in.count(64, 2); left; --left) face.eyes.push_back({.shape = shape(true)});
    for (uint32_t left = in.count(64, 2); left; --left) face.mouths.push_back({.shape = shape(true)});
    if (face.eyes.empty() || face.mouths.empty()) throw std::runtime_error("it has no expressions");
    face.blink = shape(), face.lids[0] = measure(), face.lids[1] = measure();
    for (auto& eyes : face.eyes)
        for (float& number : eyes.lids) number = in.number();
    for (uint32_t left = in.count(16, 28); left; --left) {
        FaceShapes::EyePicture& picture = face.eye_pictures.emplace_back();
        const uint32_t base = in.take<uint32_t>();
        picture.count = in.take<uint32_t>(), picture.at = base + in.take<uint32_t>(), picture.stride = in.take<uint32_t>();
        if (picture.at < base || picture.stride < 8) throw std::runtime_error("it has vertices outside the model");
        const uint32_t flags = in.take<uint32_t>();
        picture.second = flags & 1, picture.clamped = flags & 2;
        for (float& number : picture.centre) number = in.number();
    }
    if (const uint32_t looks = in.count(64 * 64, 24); looks != face.eyes.size() * face.mouths.size()) throw std::runtime_error("it does not say for each expression where the eyes look");
    else face.looks.resize(looks);
    for (auto& look : face.looks)
        for (float& number : look) number = in.number();
    if (version == 4) {
        FaceShapes::Follow& follow = face.follow.emplace();
        follow.measures[0] = measure(), follow.measures[1] = measure(), follow.reach = in.number();
        for (float& number : follow.to_picture) number = in.number();
        follow.head = in.take<uint32_t>();
        for (Vec3& row : follow.axes)
            for (float& number : row) number = in.number();
        follow.amount = in.number(), follow.roll = in.number();
        for (float& most : follow.most) most = in.number();
    }
    std::string part = in.left() >= 8 ? in.text(4) : "";
    if (part == "LIPS" || part == "LIP2") {
        if (in.take<uint32_t>() != face.mouths.size()) throw std::runtime_error("it does not have the lips for each mouth");
        if (part == "LIP2") face.lips = measure();
        for (auto& mouth : face.mouths) {
            mouth.middle = in.number(), mouth.width = in.number();
            if (part == "LIP2") mouth.between = {shape(true), shape(true)};
        }
        part = in.left() >= 8 ? in.text(4) : "";
    }
    if (part != "TRAK") return face;
    for (uint32_t left = in.count(63, 16); left; --left) {
        FaceShapes::Track& track = face.tracks.emplace_back();
        track.id = in.take<uint32_t>(), track.frames = in.take<uint32_t>();
        if (!track.frames || track.frames > 100000) throw std::runtime_error("it has a track without frames or with too many");
        for (uint32_t shapes = in.count(256, 2); shapes; --shapes) track.shapes.push_back(shape());
        if (uint64_t(track.frames) * track.shapes.size() * 4 > in.left()) throw std::runtime_error("it ends too early");
        track.weights.resize(track.frames * track.shapes.size());
        for (float& weight : track.weights) weight = in.number();
        if (!in.take<uint32_t>()) continue;
        if (uint64_t(track.frames) * 24 > in.left()) throw std::runtime_error("it ends too early");
        track.looks.resize(track.frames);
        for (auto& look : track.looks)
            for (float& number : look) number = in.number();
    }
    return face;
}

}  // namespace rb2::modloader
