// The files of Sparking! ZERO's models (.szchar, .szshade), made by the original's converter: draws as that game gave them to the graphics card,
// a skeleton, animations, and how both go with the game's own bones.
#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "other_model.h"

namespace rb2::modloader {

struct SzFile {
    struct Input {  // of a vertex
        uint32_t what, format, list, place;
    };
    struct Draw {
        std::vector<Input> inputs;
        uint32_t vertices = 0, count = 0, first = 0;  // of the vertices that its triangles use
        std::span<const uint8_t> order;               // their numbers, or empty: one after the other
        std::array<std::span<const uint8_t>, 4> lists;
        std::array<uint32_t, 4> strides{};
        enum { kAlpha = 0, kAdd = 1, kMultiply = 2, kSolid = 5 };
        uint8_t blend = 0;
        bool strip = false;
        int32_t picture = -1;  // the one that gives its colour
    };
    struct Bone {
        uint32_t parent = kNoBone;
        Vec place{};
        std::array<float, 4> turn{};
    };
    struct Bind {
        uint32_t bone;
        Matrix matrix;
    };
    struct Follow {
        uint32_t node;
        Matrix matrix;  // from the bone's space to that of the game's bone
    };
    struct Clip {
        std::string name;
        uint8_t mode = 0;
        uint32_t frames = 1, stride = 0;
        struct Track {
            uint16_t bone;
            bool moves;
        };
        std::vector<Track> tracks;
        std::span<const uint8_t> data;
    };
    struct Shade {  // the game's mesh that a draw of an .szshade colours
        uint32_t uv, vertices;
    };
    std::vector<Picture> pictures;
    std::vector<Draw> draws;
    Matrix to_game{};  // from the space of its bones to that of the game's model
    std::vector<Bone> bones;
    std::vector<std::vector<Bind>> binds;  // for each draw
    std::vector<Clip> clips;
    std::vector<Follow> follow;  // for each bone, or empty
    std::optional<Matrix> follow_back;
    std::vector<Shade> shades;  // for each draw, or empty

    // Where the bones are at rest, in their own space.
    std::vector<Matrix> rest() const;
};

Matrix turned_and_moved(const std::array<float, 4>& turn, const Vec& place);

float half_float(uint16_t bits);

// Which of the game's bones moves each bone of the file, and how to get from the space of the one to that of the other.
std::vector<std::pair<uint32_t, Matrix>> sz_followed(const SzFile& file, const std::vector<Matrix>& rest);

// Points into `file` further on. Throws std::runtime_error.
SzFile read_sz_file(const Bytes& file);

}  // namespace rb2::modloader
