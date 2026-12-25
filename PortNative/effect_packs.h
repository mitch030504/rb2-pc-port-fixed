// Effects of Xenoverse 2 (.xv2pack). RB2Effects plays them and says what to draw; here is what the game needs to find them and to draw that.
#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <span>
#include <vector>

#include "../RB2Effects/rb2effects.h"
#include "packed_file.h"

namespace rb2::modloader {

// All of them below Modloader, also of unpacked .rb2mod files.
std::vector<std::filesystem::path> find_effect_packs(const std::filesystem::path& modloader);

// The one that the game's effect asks for: its number is the CRC32 of the name without ".xv2pack". A mod whose character got another number has other
// names, so with no such file any number stands for the three digits in a name. Null without one.
const std::filesystem::path* effect_pack(std::span<const std::filesystem::path> packs, uint32_t id);

// The files with this extension (.xv2fx, .szfx) by the number in them, which the game's effects ask for. Of two with the same number it is the last.
std::map<uint32_t, std::filesystem::path> find_numbered_effects(const std::filesystem::path& modloader, std::string_view extension);

struct EffectCorner {
    std::array<float, 3> at;  // as in Xenoverse 2
    std::array<float, 4> colour;
    std::array<float, 2> uv;
};
// The triangles of a command. Its shaders cannot run here, so this is what most of them come down to: the first picture times the colours of the
// vertex and the material. `eye` is the camera, `mirrored` whether the matrix of the picture turns triangles around.
std::vector<EffectCorner> effect_corners(const Xv2FxCommand& command, const std::array<float, 3>& eye, bool mirrored);

// Red, green, blue and alpha of a picture with a DXGI_FORMAT. Throws std::runtime_error.
Bytes effect_picture(std::span<const uint8_t> data, int32_t format, uint32_t width, uint32_t height);

// The same picture with sides that are powers of two from 32 to `most`, as the game can show it.
struct PlainPicture {
    uint32_t width, height;
    Bytes pixels;
};
PlainPicture fit_picture(const Bytes& pixels, uint32_t width, uint32_t height, uint32_t most);

}  // namespace rb2::modloader
