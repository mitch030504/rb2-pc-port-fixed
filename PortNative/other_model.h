// A character model of another game, as the readers of .xv2char and .szchar give it to the converter.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "packed_file.h"

namespace rb2::modloader {

using Matrix = std::array<float, 16>;  // for row vectors, as in all of these games
using Vec = std::array<float, 3>;
constexpr uint32_t kNoBone = ~0u;

std::optional<Matrix> inverse(const Matrix& m);
Matrix times(const Matrix& a, const Matrix& b);
Vec moved(const Vec& v, const Matrix& m, float place);  // `place`: 1 for a place, 0 for a direction

struct Picture {
    enum Kind { kNone, kDxt1, kDxt5, kBc7, kRgba, kBgra };
    uint32_t width = 0, height = 0;
    Kind kind = kNone;
    enum Alpha { kSeeThrough, kIgnored, kBright } alpha = kSeeThrough;  // what its alpha is for; kBright: what is dark in it is not there
    std::vector<std::span<const uint8_t>> sizes;

    static Kind kind_of(uint32_t dxgi_format);
    static size_t bytes(Kind kind, uint32_t width, uint32_t height);  // of one size
    // The next smaller size, while there is one that fits into `data`.
    void add_size(std::span<const uint8_t> data);
};
struct Material {
    bool outline = false, both_sides = false, palette = false;
    int32_t picture = -1;
    std::array<float, 2> scale{1, 1};
};
struct Corner {
    Vec place{}, normal{};
    std::array<float, 2> uv{};
    std::array<uint32_t, 8> bone{};
    std::array<float, 8> weight{};
};
struct Source {
    struct Bone {
        uint32_t parent, node;
        std::optional<Matrix> to_node;  // from the vertices' space to that of the game's bone
    };
    struct Submesh {
        uint32_t first, count;
        std::function<Corner(uint32_t)> corner;  // by the number in `indices`, of which the reader has made sure
    };
    struct Part {
        uint32_t material, first, count;
    };
    std::vector<Bone> bones;
    std::vector<uint32_t> indices;
    std::vector<Part> parts;
    std::vector<Submesh> submeshes;
    std::vector<Material> materials;
    std::vector<Picture> pictures;
    std::vector<std::string> lost;  // for the log
};

// These use `file` further on. `rest`: where the game's bones are at rest. They throw std::runtime_error.
Source read_xv2_model(const Bytes& file);
Source read_sz_model(const Bytes& file, const std::vector<Matrix>& rest);

// Changes a model of the game with a file of `kind` (".xv2char", ".szchar", ".szshade" or ".utfur") that lies beside it. `structure` (.spr), `vertices`
// (.ioram) and `pixels` (.vram) keep the bones and the names of that model, because the game's movements need them. Returns what is lost, for the log.
// Throws std::runtime_error.
std::vector<std::string> convert_model(std::string_view kind, const Bytes& file, Bytes& structure, Bytes& vertices, Bytes& pixels);

}  // namespace rb2::modloader
