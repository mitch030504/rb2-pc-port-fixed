#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <set>
#include <stdexcept>

#include "little_reader.h"
#include "other_model.h"
#include "paths.h"

namespace rb2::modloader {
namespace {

constexpr size_t kName = 64, kVertex = 60;

std::string name_in(LittleReader& in) {
    const std::string text = in.text(kName);
    return text.substr(0, text.find('\0'));
}

Matrix matrix_in(LittleReader& in) {
    Matrix m;
    for (float& number : m) number = in.number();
    return m;
}

Picture picture_of(std::span<const uint8_t> data) {
    Picture picture;
    const auto word = [&](size_t at) {
        uint32_t value = 0;
        if (at + 4 <= data.size()) std::memcpy(&value, data.data() + at, 4);
        return value;
    };
    constexpr uint32_t kDds = 0x20534444, kDxt1 = 0x31545844, kDxt5 = 0x35545844, kDx10 = 0x30315844, kRed = 0xff, kBlue = 0xff0000;
    if (data.size() < 128 || word(0) != kDds) return picture;
    const uint32_t width = word(16), height = word(12);
    size_t at = 128;
    if (const uint32_t kind = word(84); kind == kDx10) picture.kind = Picture::kind_of(word(128)), at = 148;
    else if (kind == kDxt1 || kind == kDxt5) picture.kind = kind == kDxt1 ? Picture::kDxt1 : Picture::kDxt5;
    else if (kind == 0 && word(88) == 32 && (word(92) == kRed || word(92) == kBlue)) picture.kind = word(92) == kRed ? Picture::kRgba : Picture::kBgra;
    if (!picture.kind || !std::has_single_bit(width) || !std::has_single_bit(height) || std::max(width, height) > 8192) return {};
    picture.width = width, picture.height = height;
    for (uint32_t left = std::clamp(word(28), 1u, 16u); left && at < data.size(); --left) {
        const size_t before = picture.sizes.size();
        picture.add_size(data.subspan(at));
        if (picture.sizes.size() == before) break;
        at += picture.sizes.back().size();
    }
    return picture.sizes.empty() ? Picture() : picture;
}

Corner corner_of(const uint8_t* data, const std::vector<uint16_t>& bones) {
    std::array<float, 8> numbers;  // place, normal, picture
    std::array<int8_t, 4> which;
    std::array<float, 4> weight;
    std::memcpy(numbers.data(), data, sizeof numbers), std::memcpy(which.data(), data + 44, 4), std::memcpy(weight.data(), data + 48, 12);
    weight[3] = 1 - weight[0] - weight[1] - weight[2];
    Corner out{{numbers[0], numbers[1], numbers[2]}, {numbers[3], numbers[4], numbers[5]}, {numbers[6], numbers[7]}, {}, {}};
    out.bone.fill(bones.empty() ? kNoBone : bones[0]);
    for (size_t i = 0; i < 4; ++i)
        if (which[i] >= 0 && size_t(which[i]) < bones.size()) out.bone[i] = bones[size_t(which[i])], out.weight[i] = weight[i];
    return out;
}

}  // namespace

Source read_xv2_model(const Bytes& file) {
    LittleReader in(file);
    if (in.text(4) != "XV2H") throw std::runtime_error("it is not an .xv2char");
    if (const uint32_t version = in.take<uint32_t>(); version != 1) throw std::runtime_error("it has version " + std::to_string(version) + ", not 1");
    Source model;
    const uint32_t bones = in.count(4096, kName + 136), vertices = in.count(1 << 22, kVertex), indices = in.count(1 << 24, 4), parts = in.count(4096, kName + 20),
                   submeshes = in.count(1 << 16, 60), materials = in.count(4096, 2 * kName + 20), programs = in.count(4096, 12), pictures = in.count(4096, 4);
    for (uint32_t i = 0; i < bones; ++i) {
        name_in(in);
        const uint32_t parent = in.take<uint32_t>(), node = in.take<uint32_t>();
        matrix_in(in);  // its own place, which only the bones need that the game's skeleton does not have
        // The other place is where the game's bone is in this model.
        model.bones.push_back({parent < bones ? parent : kNoBone, node, inverse(matrix_in(in))});
    }
    const uint8_t* const first_vertex = in.bytes(size_t(vertices) * kVertex);
    for (uint32_t i = 0; i < indices; ++i)
        if (model.indices.push_back(in.take<uint32_t>()); model.indices.back() >= vertices) throw std::runtime_error("it needs a vertex that is not there");
    for (uint32_t i = 0; i < parts; ++i) {
        name_in(in);
        const uint32_t material = in.take<uint32_t>();
        in.bytes(8);
        const uint32_t first = in.take<uint32_t>(), count = in.take<uint32_t>();
        if (material >= materials || first > submeshes || count > submeshes - first) throw std::runtime_error("a part of it needs something that is not there");
        model.parts.push_back({material, first, count});
    }
    for (uint32_t i = 0; i < submeshes; ++i) {
        Source::Submesh mesh{in.take<uint32_t>(), in.take<uint32_t>(), {}};
        std::vector<uint16_t> own;
        const uint32_t used = in.take<uint32_t>();
        if (mesh.first > indices || mesh.count > indices - mesh.first || used > 24) throw std::runtime_error("a mesh of it needs something that is not there");
        for (uint32_t n = 0; n < 24; ++n)
            if (const uint16_t bone = in.take<uint16_t>(); n < used)
                if (own.push_back(bone); bone >= bones) throw std::runtime_error("a mesh of it needs a bone that is not there");
        mesh.corner = [first_vertex, own](uint32_t number) { return corner_of(first_vertex + size_t(number) * kVertex, own); };
        model.submeshes.push_back(std::move(mesh));
    }
    for (uint32_t i = 0; i < materials; ++i) {
        Material material;
        material.outline = lower(name_in(in)).contains("outline");
        name_in(in);   // of its shader
        in.bytes(8);   // which programs
        material.palette = in.take<int32_t>() >= 0;
        for (uint32_t left = in.count(4096, kName + 4); left; --left) {
            const std::string name = name_in(in);
            if (const float value = in.number(); (name == "BackFace" || name == "TwoSidedRender") && value > 0) material.both_sides = true;
        }
        const uint32_t used = in.count(4096, 16);
        for (uint32_t n = 0; n < used; ++n) {
            const int32_t picture = in.take<int32_t>();
            in.bytes(4);  // what happens beyond its edges
            const float across = in.number(), down = in.number();
            if (n == 0) material.picture = picture >= 0 && uint32_t(picture) < pictures ? picture : -1, material.scale = {across, down};
        }
        model.materials.push_back(material);
    }
    for (uint32_t i = 0; i < programs; ++i) {  // for a newer graphics card than the console's
        in.bytes(in.take<uint32_t>());
        for (uint32_t blocks = in.count(4096, kName + 12); blocks; --blocks) {
            in.bytes(kName + 8);
            for (uint32_t left = in.count(1 << 16, kName + 8); left; --left) in.bytes(kName + 8);
        }
        for (uint32_t left = in.count(4096, kName + 8); left; --left) in.bytes(kName + 8);
    }
    for (uint32_t i = 0; i < pictures; ++i) {
        const uint32_t size = in.take<uint32_t>();
        model.pictures.push_back(picture_of({in.bytes(size), size}));
    }
    std::set<uint32_t> shown;
    for (const Source::Part& part : model.parts)
        if (part.count && !model.materials[part.material].outline) shown.insert(part.material);
    const auto palettes = std::ranges::count_if(shown, [&](uint32_t i) { return model.materials[i].palette; });
    if (palettes) model.lost.push_back(std::to_string(palettes) + " of its " + std::to_string(shown.size()) + " materials take colours from a palette, which only the file's own shaders can do");
    return model;
}

}  // namespace rb2::modloader
