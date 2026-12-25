#include "effect_packs.h"

#include <algorithm>
#include <bit>
#include <cctype>
#include <cmath>
#include <optional>
#include <stdexcept>

#include "block_pictures.h"
#include "paths.h"
#include "zip.h"

namespace rb2::modloader {
namespace fs = std::filesystem;

namespace {
std::vector<fs::path> find_files(const fs::path& modloader, std::string_view extension) {
    std::vector<fs::path> found;
    std::error_code error;
    for (fs::recursive_directory_iterator entry(modloader, fs::directory_options::skip_permission_denied, error), end; !error && entry != end; entry.increment(error))
        if (lower(utf8(entry->path().extension())) == extension && is_own_file(entry->path(), modloader)) found.push_back(entry->path());
    std::ranges::sort(found);
    return found;
}
}  // namespace

std::vector<fs::path> find_effect_packs(const fs::path& modloader) { return find_files(modloader, ".xv2pack"); }

std::map<uint32_t, fs::path> find_numbered_effects(const fs::path& modloader, std::string_view extension) {
    std::map<uint32_t, fs::path> found;
    for (const fs::path& path : find_files(modloader, extension)) {
        try {
            std::istringstream file = open_mod_file(path);
            std::array<unsigned char, 12> head{};
            if (file.read(reinterpret_cast<char*>(head.data()), head.size())) found[uint32_t(head[8]) | head[9] << 8 | head[10] << 16 | uint32_t(head[11]) << 24] = path;
        } catch (const std::exception&) {  // cannot be read: as if it was not there
        }
    }
    return found;
}

const fs::path* effect_pack(std::span<const fs::path> packs, uint32_t id) {
    for (const fs::path& pack : packs)
        if (zip::crc32(utf8(pack.stem())) == id) return &pack;
    for (const fs::path& pack : packs) {
        std::string name = utf8(pack.stem());
        for (size_t at = 0; at + 3 <= name.size(); ++at) {
            const auto digit = [&](size_t i) { return name[i] >= '0' && name[i] <= '9'; };
            if (!digit(at) || !digit(at + 1) || !digit(at + 2) || (at && name[at - 1] != '_') || (at + 3 < name.size() && name[at + 3] != '_' && name[at + 3] != '.')) continue;
            const std::string own = name.substr(at, 3);
            for (int number = 0; number < 1000; ++number) {
                name[at] = char('0' + number / 100), name[at + 1] = char('0' + number / 10 % 10), name[at + 2] = char('0' + number % 10);
                if (zip::crc32(name) == id) return &pack;
            }
            name.replace(at, 3, own);
        }
    }
    return nullptr;
}

std::vector<EffectCorner> effect_corners(const Xv2FxCommand& command, const std::array<float, 3>& eye, bool mirrored) {
    using Four = std::array<float, 4>;
    constexpr int kVertex = 17;
    // Four numbers of a block of constants; `missing` when the block is not there or they are all 0.
    const auto four = [](const void* block, int32_t size, int32_t at, const Four& missing) {
        if (!block || size < at + 16) return missing;
        Four out;
        std::copy_n(static_cast<const float*>(block) + at / 4, 4, out.begin());
        return out == Four{} ? missing : out;
    };
    const bool model = command.indexCount > 0;
    const Four white{1, 1, 1, 1}, tint = four(command.constantsA[3], command.constantsASize[3], 0x50, white), scale = four(command.constantsB[2], command.constantsBSize[2], 0x210, white);
    const Four scroll = four(command.constantsA[3], command.constantsASize[3], 0x10, {}), size = model ? four(command.constantsA[1], command.constantsASize[1], 0x10, white) : white;
    const float fade = four(command.constantsB[4], command.constantsBSize[4], 0xd0, white)[3];
    const float* const world = command.world;

    // A model without colours has zeros there.
    bool coloured = !model;
    for (int32_t i = 0; i < command.vertexCount && !coloured; ++i)
        for (int c = 11; c < 15; ++c) coloured |= command.vertices[i * kVertex + c] != 0;

    const int32_t count = (model ? command.indexCount : command.vertexCount) / 3 * 3;
    std::vector<EffectCorner> corners;
    corners.reserve(size_t(std::max(count, 0)));
    for (int32_t i = 0; i < count; i += 3) {
        std::array<EffectCorner, 3> triangle;
        float towards = 0;  // whether it looks at the camera, by its normals
        bool good = true;
        for (int32_t k = 0; k < 3; ++k) {
            const int32_t index = model ? command.indices[i + k] : i + k;
            if (index < 0 || index >= command.vertexCount) {
                good = false;
                break;
            }
            const float* const v = command.vertices + ptrdiff_t(index) * kVertex;
            EffectCorner& to = triangle[size_t(k)];
            for (size_t c = 0; c < 3; ++c) {
                to.at[c] = v[0] * world[c] + v[1] * world[4 + c] + v[2] * world[8 + c] + world[12 + c];
                towards += (v[3] * world[c] + v[4] * world[4 + c] + v[5] * world[8 + c]) * (eye[c] - to.at[c]);
                good &= std::isfinite(to.at[c]);
            }
            for (size_t c = 0; c < 4; ++c) to.colour[c] = std::clamp((coloured ? v[11 + c] : 1) * tint[c] * scale[c] * (c == 3 ? fade : 1), 0.f, 1.f);
            to.uv = {v[9] * size[0] + scroll[0], v[10] * size[1] + scroll[1]};
        }
        // Direct3D's numbers: 1 leaves out the front, 2 the back.
        const int side = mirrored && command.state[1] ? 3 - command.state[1] : command.state[1];
        if (good && (!model || !side || towards == 0 || (towards > 0) == (side == 2))) corners.insert(corners.end(), triangle.begin(), triangle.end());
    }
    return corners;
}

Bytes effect_picture(std::span<const uint8_t> data, int32_t format, uint32_t width, uint32_t height) {
    const size_t pixels = size_t(width) * height, blocks = size_t((width + 3) / 4) * ((height + 3) / 4);
    const auto need = [&](size_t bytes) {
        if (!pixels || width > 8192 || height > 8192 || data.size() < bytes) throw std::runtime_error("a picture ends too early");
    };
    switch (format) {
    case 28: case 29: case 87: case 88: case 91: case 93: {  // 32 bits
        need(pixels * 4);
        Bytes out(data.begin(), data.begin() + ptrdiff_t(pixels * 4));
        for (size_t i = 0; format > 80 && i < out.size(); i += 4) std::swap(out[i], out[i + 2]);
        for (size_t i = 3; (format == 88 || format == 93) && i < out.size(); i += 4) out[i] = 255;
        return out;
    }
    case 71: case 72: need(blocks * 8); return unpack_dxt(data, width, height, false);
    case 77: case 78: need(blocks * 16); return unpack_dxt(data, width, height, true);
    case 98: case 99: need(blocks * 16); return unpack_bc7(data, width, height);
    case 74: case 75: {  // DXT3: four bits of alpha for each pixel, then the colours as in DXT1
        need(blocks * 16);
        Bytes colours;
        for (size_t i = 0; i < blocks; ++i) colours.insert(colours.end(), data.begin() + ptrdiff_t(i * 16 + 8), data.begin() + ptrdiff_t(i * 16 + 16));
        Bytes out = unpack_dxt(colours, width, height, false);
        for (size_t y = 0; y < height; ++y)
            for (size_t x = 0; x < width; ++x) {
                const size_t in = y % 4 * 4 + x % 4, block = y / 4 * ((width + 3) / 4) + x / 4;
                out[(y * width + x) * 4 + 3] = uint8_t((data[block * 16 + in / 2] >> in % 2 * 4 & 15) * 17);
            }
        return out;
    }
    case 80: {  // BC4, which is the alpha of a DXT5
        need(blocks * 8);
        Bytes as_alpha;
        for (size_t i = 0; i < blocks; ++i) as_alpha.insert(as_alpha.end(), data.begin() + ptrdiff_t(i * 8), data.begin() + ptrdiff_t(i * 8 + 8)), as_alpha.resize(as_alpha.size() + 8);
        Bytes out = unpack_dxt(as_alpha, width, height, true);
        for (size_t i = 0; i < out.size(); i += 4) out[i] = out[i + 1] = out[i + 2] = out[i + 3], out[i + 3] = 255;
        return out;
    }
    }
    throw std::runtime_error("a picture has format " + std::to_string(format) + ", which this port cannot read");
}

PlainPicture fit_picture(const Bytes& pixels, uint32_t width, uint32_t height, uint32_t most) {
    PlainPicture out{std::clamp(std::bit_ceil(width), 32u, most), std::clamp(std::bit_ceil(height), 32u, most), {}};
    if (pixels.size() < size_t(width) * height * 4 || !width || !height) throw std::runtime_error("a picture ends too early");
    out.pixels.resize(size_t(out.width) * out.height * 4);
    for (uint32_t y = 0; y < out.height; ++y)
        for (uint32_t x = 0; x < out.width; ++x) {
            // All pixels that become this one.
            const uint32_t left = x * width / out.width, right = std::max((x + 1) * width / out.width, left + 1), top = y * height / out.height, bottom = std::max((y + 1) * height / out.height, top + 1);
            std::array<uint32_t, 4> sum{};
            for (uint32_t j = top; j < bottom; ++j)
                for (uint32_t i = left; i < right; ++i)
                    for (size_t c = 0; c < 4; ++c) sum[c] += pixels[(size_t(j) * width + i) * 4 + c];
            for (size_t c = 0; c < 4; ++c) out.pixels[(size_t(y) * out.width + x) * 4 + c] = uint8_t(sum[c] / ((right - left) * (bottom - top)));
        }
    return out;
}

}  // namespace rb2::modloader
