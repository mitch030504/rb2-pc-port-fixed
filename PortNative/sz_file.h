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

// The colours of a UE material are the only pictures that the graphics card is told to read as sRGB.
bool is_sz_colour(uint32_t dxgi_format);

// Which of the game's bones moves each bone of the file, and how to get from the space of the one to that of the other.
std::vector<std::pair<uint32_t, Matrix>> sz_followed(const SzFile& file, const std::vector<Matrix>& rest);

// The tables of the part with the draws, which is all there is in an .szfx.
struct SzTables {
    struct Input : SzFile::Input {
        uint32_t each;  // not 0: one for each copy, not for each vertex
    };
    struct Program {
        uint32_t vertices, pixels;  // blobs, as everything below that is one of a list of bytes
        std::vector<Input> inputs;
    };
    struct Picture {
        uint32_t width, height, format;
        std::vector<uint32_t> sizes;
    };
    struct List {
        uint32_t blob = kNoBone, at = 0, size = 0, stride = 0, format = 0;
    };
    struct Draw {
        uint32_t program = 0, vertices = 0, order = 0, count = 0, first = 0;
        uint8_t blend = 0;
        bool strip = false, to_camera = false;
        std::array<uint32_t, 4> lists{kNoBone, kNoBone, kNoBone, uint32_t(-2)}, strides{};  // -1: the blob that comes with the frame
        std::array<uint32_t, 12> numbers{};    // 6 for the vertices, 6 for the pixels
        std::array<uint32_t, 32> pictures{};   // 16 and 16, like the next one
        std::array<List, 32> values{};
        std::array<uint32_t, 5> masks{};
    };
    struct Now {  // draw `draw` this many times with this blob
        uint32_t draw, copies, blob;
    };
    struct Frame {
        uint32_t flags = 0;
        Vec place{};
        std::vector<Now> draws;
    };
    Matrix to_game{};
    float exposure = 1;
    std::vector<Program> programs;
    std::vector<Picture> pictures;
    std::vector<Draw> draws;
    std::vector<Frame> frames;
    std::span<const uint8_t> blob(uint32_t number) const;  // empty when there is none
    // The shader alone knows what each picture is for: a guess, the largest one with colours, the first of equal ones. -1: none.
    int32_t main_picture(const Draw& draw) const;

    struct Range {
        uint32_t at, size;
    };
    std::vector<Range> ranges;
    std::span<const uint8_t> data;
};
// Points into `bytes` further on. Throws std::runtime_error.
SzTables read_sz_tables(std::span<const uint8_t> bytes);

// Points into `file` further on. Throws std::runtime_error.
SzFile read_sz_file(const Bytes& file);

}  // namespace rb2::modloader
