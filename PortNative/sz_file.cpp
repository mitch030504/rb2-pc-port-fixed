#include "sz_file.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <stdexcept>

#include "little_reader.h"

namespace rb2::modloader {
namespace {

constexpr uint32_t kMostParts = 1 << 16;

std::string short_text(LittleReader& in) { return in.text(in.take<uint16_t>()); }

Matrix matrix_in(LittleReader& in) {
    Matrix out;
    for (float& number : out) number = in.number();
    return out;
}

// The part with the draws.
void read_draws(std::span<const uint8_t> bytes, SzFile& out) {
    const SzTables tables = read_sz_tables(bytes);
    for (const auto& from : tables.pictures) {
        Picture& picture = out.pictures.emplace_back();
        picture.width = from.width, picture.height = from.height, picture.kind = Picture::kind_of(from.format);
        if (!picture.kind || !std::has_single_bit(picture.width) || !std::has_single_bit(picture.height) || std::max(picture.width, picture.height) > 8192) {
            picture = {};
            continue;
        }
        for (const uint32_t number : from.sizes) picture.add_size(tables.blob(number));
        if (picture.sizes.empty()) picture = {};
    }
    for (const auto& from : tables.draws) {
        SzFile::Draw& draw = out.draws.emplace_back();
        for (const auto& input : tables.programs[from.program].inputs)
            if (!input.each) draw.inputs.push_back(input);
        draw.blend = from.blend == 3 ? uint8_t(SzFile::Draw::kSolid) : from.blend, draw.strip = from.strip;
        draw.vertices = from.vertices, draw.count = from.count, draw.first = from.first, draw.strides = from.strides;
        draw.order = tables.blob(from.order);
        for (size_t n = 0; n < 4; ++n) draw.lists[n] = tables.blob(from.lists[n]);
        draw.picture = tables.main_picture(from);
    }
}

}  // namespace

bool is_sz_colour(uint32_t dxgi_format) { return std::ranges::contains(std::array{29u, 72u, 75u, 78u, 91u, 99u}, dxgi_format); }

std::span<const uint8_t> SzTables::blob(uint32_t number) const {
    if (number >= ranges.size()) return {};
    const auto [at, size] = ranges[number];
    if (at > data.size() || size > data.size() - at) throw std::runtime_error("it ends too early");
    return data.subspan(at, size);
}

int32_t SzTables::main_picture(const Draw& draw) const {
    int32_t out = -1;
    const auto size = [&](size_t of) { return uint64_t(pictures[of].width) * pictures[of].height; };
    for (const uint32_t picture : std::span(draw.pictures).subspan(16))
        if (picture < pictures.size() && is_sz_colour(pictures[picture].format) && (out < 0 || size(picture) > size(size_t(out)))) out = int32_t(picture);
    return out;
}

SzTables read_sz_tables(std::span<const uint8_t> bytes) {
    LittleReader in(bytes);
    if (in.text(4) != "SZFX") throw std::runtime_error("it has no draws");
    const uint32_t version = in.take<uint32_t>();
    if (version < 1 || version > 4) throw std::runtime_error("its draws have version " + std::to_string(version) + ", not 1 to 4");
    in.bytes(4);
    const uint32_t frames = in.take<uint32_t>(), blobs = in.count(kMostParts, 8), programs = in.count(kMostParts, 12), pictures = in.count(kMostParts, 16), draws = in.count(4096, 0x9c);
    SzTables out;
    out.to_game = in.take<Matrix>(), out.exposure = in.take<float>();
    in.bytes(12);
    for (uint32_t i = 0; i < blobs; ++i) out.ranges.push_back(in.take<SzTables::Range>());
    for (uint32_t i = 0; i < programs; ++i) {
        auto& program = out.programs.emplace_back(SzTables::Program{in.take<uint32_t>(), in.take<uint32_t>(), {}});
        for (uint32_t left = in.count(32, 20); left; --left) program.inputs.push_back(in.take<SzTables::Input>());
    }
    for (uint32_t i = 0; i < pictures; ++i) {
        auto& picture = out.pictures.emplace_back(SzTables::Picture{in.take<uint32_t>(), in.take<uint32_t>(), in.take<uint32_t>(), {}});
        for (uint32_t left = in.count(16, 4); left; --left) picture.sizes.push_back(in.take<uint32_t>());
    }
    for (uint32_t i = 0; i < draws; ++i) {
        SzTables::Draw& draw = out.draws.emplace_back();
        const uint32_t buffers = version >= 4 ? 4 : 3, slots = version >= 4 ? 16 : 8;
        draw.program = in.take<uint32_t>();
        if (draw.program >= programs) throw std::runtime_error("a draw of it needs something that is not there");
        draw.blend = in.take<uint8_t>(), draw.strip = in.take<uint8_t>() != 0, draw.to_camera = in.take<uint8_t>() != 0;
        in.bytes(1);
        draw.vertices = in.take<uint32_t>(), draw.order = in.take<uint32_t>(), draw.count = in.take<uint32_t>();
        if (version >= 4) draw.first = in.take<uint32_t>();
        for (uint32_t n = 0; n < buffers; ++n) draw.lists[n] = in.take<uint32_t>();
        for (uint32_t n = 0; n < buffers; ++n) draw.strides[n] = in.take<uint32_t>();
        draw.numbers = in.take<std::array<uint32_t, 12>>();
        draw.pictures.fill(kNoBone);
        for (uint32_t n = 0; n < slots * 2; ++n) draw.pictures[n < slots ? n : 16 + n - slots] = in.take<uint32_t>();
        draw.masks = in.take<std::array<uint32_t, 5>>();
        if (version >= 3) draw.values = in.take<std::array<SzTables::List, 32>>();
    }
    for (uint32_t i = 0; i < frames; ++i) {  // when to draw what, which is for effects
        SzTables::Frame& frame = out.frames.emplace_back();
        const uint32_t count = in.take<uint32_t>();
        if (version >= 2) frame.flags = in.take<uint32_t>(), frame.place = in.take<Vec>();
        if (count > in.left() / 12) throw std::runtime_error("it ends too early");
        frame.draws.resize(count);
        for (SzTables::Now& now : frame.draws) now = in.take<SzTables::Now>();
    }
    in.bytes((16 - (bytes.size() - in.left()) % 16) % 16);
    out.data = bytes.last(in.left());
    return out;
}

Matrix turned_and_moved(const std::array<float, 4>& turn, const Vec& place) {
    const float length = std::sqrt(turn[0] * turn[0] + turn[1] * turn[1] + turn[2] * turn[2] + turn[3] * turn[3]);
    const auto [x, y, z, w] = length > 1e-6f ? std::array{turn[0] / length, turn[1] / length, turn[2] / length, turn[3] / length} : std::array{0.f, 0.f, 0.f, 1.f};
    return {1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w), 0, 2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w), 0,
            2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y), 0, place[0], place[1], place[2], 1};
}

std::vector<Matrix> SzFile::rest() const {
    std::vector<Matrix> out;
    for (const Bone& bone : bones) {
        const Matrix own = turned_and_moved(bone.turn, bone.place);
        out.push_back(bone.parent < out.size() ? times(own, out[bone.parent]) : own);
    }
    return out;
}

SzFile read_sz_file(const Bytes& file) {
    LittleReader in(file);
    if (in.text(4) != "SZCH") throw std::runtime_error("it is not a file of the original's converter");
    if (const uint32_t version = in.take<uint32_t>(); version != 1) throw std::runtime_error("it has version " + std::to_string(version) + ", not 1");
    SzFile out;
    const uint32_t size = in.take<uint32_t>();
    read_draws({in.bytes(size), size}, out);
    in.bytes((16 - (file.size() - in.left()) % 16) % 16);
    out.to_game = matrix_in(in);
    for (uint32_t left = in.count(4096, 32); left; --left) {
        SzFile::Bone& bone = out.bones.emplace_back(SzFile::Bone{in.take<uint32_t>(), {}, {}});
        for (float& number : bone.place) number = in.number();
        for (float& number : bone.turn) number = in.number();
        if (bone.parent >= out.bones.size() - 1) bone.parent = kNoBone;  // they come before
    }
    const auto bones = uint32_t(out.bones.size());
    for (uint32_t left = in.count(4096, 4); left; --left) {
        auto& list = out.binds.emplace_back();
        for (uint32_t more = in.count(1024, 68); more; --more) {
            const uint32_t bone = in.take<uint32_t>();
            if (bone >= bones) throw std::runtime_error("a draw of it needs a bone that is not there");
            list.push_back({bone, matrix_in(in)});
        }
    }
    if (out.binds.size() != out.draws.size()) throw std::runtime_error("it does not say which bones move its draws");
    for (uint32_t left = in.count(4096, 15); left; --left) {
        SzFile::Clip& clip = out.clips.emplace_back();
        clip.name = short_text(in);
        clip.mode = in.take<uint8_t>();
        in.bytes(4);  // its speed: it follows the game's own animation instead
        clip.frames = in.take<uint32_t>();
        for (uint32_t more = in.count(bones, 4); more; --more) {
            const uint16_t bone = in.take<uint16_t>(), flags = in.take<uint16_t>();
            if (bone >= bones) throw std::runtime_error("an animation of it needs a bone that is not there");
            clip.tracks.push_back({bone, (flags & 1) != 0});
            clip.stride += flags & 1 ? 20 : 8;
        }
        if (!clip.frames || clip.frames > 100'000) throw std::runtime_error("an animation of it has no length");
        const size_t bytes = size_t(clip.frames) * clip.stride;
        clip.data = {in.bytes(bytes), bytes};
    }
    const auto next_is = [&](const char* tag) {
        const bool is = in.left() >= 4 && std::memcmp(file.data() + file.size() - in.left(), tag, 4) == 0;
        if (is) in.bytes(4);
        return is;
    };
    if (next_is("FOLW")) {
        if (in.take<uint32_t>() != bones) throw std::runtime_error("it does not say how its bones follow the game's");
        for (uint32_t i = 0; i < bones; ++i) {
            const uint32_t node = in.take<uint32_t>();
            out.follow.push_back({node, matrix_in(in)});
        }
        out.follow_back = matrix_in(in);
    }
    // The original steps over these two as well.
    if (next_is("EYES"))
        for (uint32_t left = in.count(4096, 24); left; --left) {
            in.bytes(8);
            const uint32_t size = in.count(1 << 30, 1);
            in.bytes(size);
            in.bytes((4 - size % 4) % 4);
            in.bytes(size_t(in.count(1 << 24, 16)) * 16);
            in.bytes(size_t(in.count(1 << 24, 12)) * 12);
            for (uint32_t more = in.count(1 << 24, 22); more; --more) in.bytes(size_t(in.take<uint16_t>()) + 20);
        }
    if (next_is("NAME"))
        for (uint32_t left = in.count(1 << 24, 2); left; --left) short_text(in);
    if (next_is("BRDG")) {
        if (in.take<uint32_t>() != out.draws.size()) throw std::runtime_error("it does not say which meshes its draws are for");
        for (size_t i = 0; i < out.draws.size(); ++i) out.shades.push_back(in.take<SzFile::Shade>());
    }
    return out;
}

}  // namespace rb2::modloader
