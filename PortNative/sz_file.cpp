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

// The colours of a UE material are the only pictures that the graphics card is told to read as sRGB.
bool is_colour(uint32_t dxgi_format) { return std::ranges::contains(std::array{29u, 72u, 75u, 78u, 91u, 99u}, dxgi_format); }

// The part with the draws.
void read_draws(std::span<const uint8_t> bytes, SzFile& out) {
    LittleReader in(bytes);
    if (in.text(4) != "SZFX") throw std::runtime_error("it has no draws");
    const uint32_t version = in.take<uint32_t>();
    if (version < 1 || version > 4) throw std::runtime_error("its draws have version " + std::to_string(version) + ", not 1 to 4");
    in.bytes(4);
    const uint32_t frames = in.take<uint32_t>(), blobs = in.count(kMostParts, 8), programs = in.count(kMostParts, 12), pictures = in.count(kMostParts, 16), draws = in.count(4096, 0x9c);
    in.bytes(80);

    struct Range {
        uint32_t at, size;
    };
    std::vector<Range> ranges;
    for (uint32_t i = 0; i < blobs; ++i) ranges.push_back(in.take<Range>());
    std::vector<std::vector<SzFile::Input>> inputs;
    for (uint32_t i = 0; i < programs; ++i) {
        in.bytes(8);  // the programs, for a newer graphics card than the console's
        auto& list = inputs.emplace_back();
        for (uint32_t left = in.count(32, 20); left; --left) {
            list.push_back(in.take<SzFile::Input>());
            if (in.take<uint32_t>()) list.pop_back();  // not one for each vertex
        }
    }
    struct Sizes {
        uint32_t format;
        std::vector<uint32_t> blobs;
    };
    std::vector<Sizes> sizes;
    for (uint32_t i = 0; i < pictures; ++i) {
        Picture& picture = out.pictures.emplace_back();
        picture.width = in.take<uint32_t>(), picture.height = in.take<uint32_t>();
        const uint32_t format = in.take<uint32_t>();
        picture.kind = Picture::kind_of(format);
        auto& own = sizes.emplace_back(Sizes{format, {}});
        for (uint32_t left = in.count(16, 4); left; --left) own.blobs.push_back(in.take<uint32_t>());
    }
    struct Lists {
        uint32_t order;
        std::array<uint32_t, 4> vertices;
    };
    std::vector<Lists> lists;
    for (uint32_t i = 0; i < draws; ++i) {
        SzFile::Draw& draw = out.draws.emplace_back();
        Lists& own = lists.emplace_back();
        const uint32_t program = in.take<uint32_t>(), buffers = version >= 4 ? 4 : 3, slots = version >= 4 ? 16 : 8;
        if (program >= programs) throw std::runtime_error("a draw of it needs something that is not there");
        draw.inputs = inputs[program];
        draw.blend = in.take<uint8_t>(), draw.strip = in.take<uint8_t>() != 0;
        if (draw.blend == 3) draw.blend = SzFile::Draw::kSolid;
        in.bytes(2);
        draw.vertices = in.take<uint32_t>(), own.order = in.take<uint32_t>(), draw.count = in.take<uint32_t>();
        if (version >= 4) draw.first = in.take<uint32_t>();
        own.vertices.fill(kNoBone);
        for (uint32_t n = 0; n < buffers; ++n) own.vertices[n] = in.take<uint32_t>();
        for (uint32_t n = 0; n < buffers; ++n) draw.strides[n] = in.take<uint32_t>();
        in.bytes((12 + slots) * 4);  // numbers for the programs, and pictures for the vertices
        // The shader alone knows what each picture is for: a guess, the largest one with colours, the first of equal ones.
        for (uint32_t n = 0; n < slots; ++n) {
            const int32_t picture = in.take<int32_t>();
            if (picture < 0 || uint32_t(picture) >= pictures || !is_colour(sizes[size_t(picture)].format)) continue;
            const auto size = [&](int32_t of) { return uint64_t(out.pictures[size_t(of)].width) * out.pictures[size_t(of)].height; };
            if (draw.picture < 0 || size(picture) > size(draw.picture)) draw.picture = picture;
        }
        in.bytes(20 + (version >= 3 ? 32 * 20 : 0));
    }
    for (uint32_t i = 0; i < frames; ++i) {  // when to draw what, which is for effects
        const uint32_t count = in.take<uint32_t>();
        in.bytes(size_t(count) * 12 + (version >= 2 ? 16 : 0));
    }
    in.bytes((16 - (bytes.size() - in.left()) % 16) % 16);
    const size_t base = bytes.size() - in.left();
    const auto blob = [&](uint32_t number) -> std::span<const uint8_t> {
        if (number >= ranges.size()) return {};
        const auto [at, size] = ranges[number];
        if (base + at > bytes.size() || size > bytes.size() - base - at) throw std::runtime_error("it ends too early");
        return {bytes.data() + base + at, size};
    };
    for (uint32_t i = 0; i < pictures; ++i) {
        Picture& picture = out.pictures[i];
        if (!picture.kind || !std::has_single_bit(picture.width) || !std::has_single_bit(picture.height) || std::max(picture.width, picture.height) > 8192) {
            picture = {};
            continue;
        }
        for (const uint32_t number : sizes[i].blobs) picture.add_size(blob(number));
        if (picture.sizes.empty()) picture = {};
    }
    for (uint32_t i = 0; i < draws; ++i) {
        out.draws[i].order = blob(lists[i].order);
        for (size_t n = 0; n < 4; ++n) out.draws[i].lists[n] = blob(lists[i].vertices[n]);
    }
}

}  // namespace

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
