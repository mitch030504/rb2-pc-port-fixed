#include "face_poses.h"

#include <algorithm>
#include <cmath>

#include "little_reader.h"

namespace rb2::modloader {

BonePose blend(const BonePose& from, const BonePose& to, float part) {
    float same = 0, length = 0;
    for (size_t i = 3; i < 7; ++i) same += from[i] * to[i];
    BonePose out;
    for (size_t i = 0; i < out.size(); ++i) out[i] = from[i] + ((i > 2 && i < 7 && same < 0 ? -to[i] : to[i]) - from[i]) * part;
    for (size_t i = 3; i < 7; ++i) length += out[i] * out[i];
    length = std::sqrt(length);
    for (size_t i = 3; i < 7; ++i) out[i] = length > 1e-8f ? out[i] / length : i == 6;
    return out;
}

std::array<float, 16> matrix(const BonePose& p) {
    float x = p[3], y = p[4], z = p[5], w = p[6];
    const float length = std::sqrt(x * x + y * y + z * z + w * w);
    if (length > 1e-8f) x /= length, y /= length, z /= length, w /= length;
    else x = y = z = 0, w = 1;
    const float turn[3][3] = {{1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w)},
                              {2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w)},
                              {2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y)}};
    const float stretch[3][3] = {{p[7], p[8], p[9]}, {p[8], p[10], p[11]}, {p[9], p[11], p[12]}};
    std::array<float, 16> out{};
    for (size_t i = 0; i < 3; ++i)
        for (size_t j = 0; j < 3; ++j)
            for (size_t k = 0; k < 3; ++k) out[i * 4 + j] += stretch[i][k] * turn[k][j];
    out[12] = p[0], out[13] = p[1], out[14] = p[2], out[15] = 1;
    return out;
}

std::vector<BonePose> FacePoses::look(const FaceRegion& region, float picture) const {
    const auto next = std::ranges::upper_bound(region.pictures, picture, {}, &FaceRegion::Picture::number);
    const auto& to = next == region.pictures.end() ? region.pictures.back() : *next;
    const auto& from = next == region.pictures.begin() || next == region.pictures.end() ? to : next[-1];
    const float part = to.number > from.number ? (picture - from.number) / (to.number - from.number) : 0;
    std::vector<BonePose> out;
    for (const auto& [bone, second] : region.bones) out.push_back(blend(poses[from.poses[second]][bone], poses[to.poses[second]][bone], part));
    return out;
}

FacePoses read_face_poses(const Bytes& file) {
    LittleReader in(file);
    if (in.text(4) != "XV2F") throw std::runtime_error("it is not an .xv2face");
    if (const uint32_t version = in.take<uint32_t>(); version != 2) throw std::runtime_error("it has version " + std::to_string(version) + ", not 2");
    const auto text = [&] { return in.text(in.take<uint16_t>()); };
    FacePoses face;
    const uint32_t bones = in.count(4096, 2);
    for (uint32_t i = 0; i < bones; ++i) face.bones.push_back(text());
    const uint32_t poses = in.count(4096, 2 + bones * sizeof(BonePose));
    for (uint32_t i = 0; i < poses; ++i) {
        text();  // its name
        auto& pose = face.poses.emplace_back(bones);
        for (BonePose& bone : pose)
            for (float& number : bone) number = in.number();
    }
    const uint32_t regions = in.count(16, 10);
    for (uint32_t i = 0; i < regions; ++i) {
        const std::string name = text();
        FaceRegion region{.mouth = name == "mouth", .bones = {}, .pictures = {}};
        for (uint32_t left = in.count(bones, 3); left; --left) {
            const uint16_t bone = in.take<uint16_t>();
            region.bones.push_back({bone, in.take<uint8_t>() != 0});
            if (bone >= bones) throw std::runtime_error("it moves a bone that is not there");
        }
        for (uint32_t left = in.count(4096, 8); left; --left) {
            const float number = in.number();
            const uint16_t first = in.take<uint16_t>(), second = in.take<uint16_t>();
            if (first >= poses || second >= poses) throw std::runtime_error("it needs a pose that is not there");
            region.pictures.push_back({number, {first, second}});
        }
        std::ranges::stable_sort(region.pictures, {}, &FaceRegion::Picture::number);
        if ((region.mouth || name == "eye") && !region.pictures.empty()) face.regions.push_back(std::move(region));
    }
    return face;
}

}  // namespace rb2::modloader
