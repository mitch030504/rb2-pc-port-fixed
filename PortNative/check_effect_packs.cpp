// What effect_packs.cpp makes of names, triangles and pictures, with made-up ones.
#undef NDEBUG
#include <unistd.h>

#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

#include "effect_packs.h"
#include "zip.h"

using namespace rb2::modloader;

int main() {
    // A pack is found by its name, also when the mod got another number.
    const std::vector<std::filesystem::path> packs{"A/012_5_kick.xv2pack", "B/beam.xv2pack"};
    assert(effect_pack(packs, rb2::zip::crc32("beam")) == &packs[1]);
    assert(effect_pack(packs, rb2::zip::crc32("012_5_kick")) == &packs[0]);
    assert(effect_pack(packs, rb2::zip::crc32("304_5_kick")) == &packs[0]);
    assert(!effect_pack(packs, rb2::zip::crc32("304_6_kick")));

    // A triangle at z = 0 that looks at +z, moved by (1, 0, 0).
    std::array<float, 3 * 17> vertices{};
    for (size_t i = 0; i < 3; ++i) vertices[i * 17 + i] = 1, vertices[i * 17 + 5] = 1, vertices[i * 17 + 9] = .5f;
    vertices[2 * 17 + 2] = 0;
    const std::array<int32_t, 6> indices{0, 1, 2, 0, 1, 9};
    std::array<float, 0x70 / 4> scroll{};
    std::array<float, 0x20 / 4> scale{};
    std::array<float, 0x220 / 4> tint{};
    scroll[4] = .25f, scroll[0x50 / 4 + 1] = .5f, scroll[0x50 / 4 + 3] = 1;
    scale[4] = 2, scale[5] = 1;
    for (size_t i = 0; i < 4; ++i) tint[0x210 / 4 + i] = .5f;
    Xv2FxCommand command{};
    command.world[0] = command.world[5] = command.world[10] = command.world[15] = command.world[12] = 1;
    command.vertices = vertices.data(), command.vertexCount = 3, command.indices = indices.data(), command.indexCount = 6;
    command.constantsA[1] = scale.data(), command.constantsASize[1] = sizeof scale, command.constantsA[3] = scroll.data(), command.constantsASize[3] = sizeof scroll;
    command.constantsB[2] = tint.data(), command.constantsBSize[2] = sizeof tint;
    command.state[1] = 2;  // not the back
    const auto corners = effect_corners(command, {0, 0, 5}, false);
    assert(corners.size() == 3);  // the triangle with a corner that is not there is left out
    assert((corners[0].at == std::array<float, 3>{2, 0, 0}));
    assert((corners[0].colour == std::array<float, 4>{0, .25f, 0, .5f}));  // without colours of its own it is white
    assert((corners[0].uv == std::array<float, 2>{1.25f, 0}));
    assert(effect_corners(command, {0, 0, -5}, false).empty());
    command.state[1] = 1;
    assert(effect_corners(command, {0, 0, 5}, false).empty() && effect_corners(command, {0, 0, 5}, true).size() == 3);
    command.indexCount = 0;  // particles have their own colours and both sides
    assert(effect_corners(command, {0, 0, 5}, false).size() == 3 && effect_corners(command, {0, 0, 5}, false)[0].colour[3] == 0);

    // One pixel of BGRA; a block of DXT3 that is white and half there; one of BC4 that is grey.
    const Bytes bgra{1, 2, 3, 4};
    assert((effect_picture(bgra, 87, 1, 1) == Bytes{3, 2, 1, 4}) && (effect_picture(bgra, 28, 1, 1) == bgra) && (effect_picture(bgra, 88, 1, 1) == Bytes{3, 2, 1, 255}));
    Bytes dxt3(16, 0x88), bc4(8, 0);
    for (size_t i = 8; i < 16; ++i) dxt3[i] = i < 12 ? 255 : 0;
    bc4[0] = bc4[1] = 100;
    assert((effect_picture(dxt3, 74, 1, 1) == Bytes{255, 255, 255, 0x88}) && (effect_picture(bc4, 80, 1, 1) == Bytes{100, 100, 100, 255}));
    for (const auto& [form, size] : {std::pair{87, 3}, std::pair{71, 7}, std::pair{2, 16}}) try {
        effect_picture(Bytes(size_t(size)), form, 1, 1);
        assert(false);
    } catch (const std::runtime_error&) {}

    const PlainPicture wide = fit_picture(Bytes(size_t(512) * 2 * 4, 7), 512, 2, 256);
    assert(wide.width == 256 && wide.height == 32 && wide.pixels.size() == size_t(256) * 32 * 4 && wide.pixels.back() == 7);
    // Other files are found by the number in them, whatever they are called. One that is too short is not one.
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / ("check_effect_packs" + std::to_string(getpid()));
    std::filesystem::create_directories(folder / "Effects");
    std::ofstream(folder / "Effects/a.SZFX", std::ios::binary) << "SZFX" << std::string("\4\0\0\0\1\2\3\4....", 12);
    std::ofstream(folder / "b.szfx", std::ios::binary) << "SZFX";
    const auto found = find_numbered_effects(folder, ".szfx");
    assert(found.size() == 1 && found.at(0x04030201).filename() == "a.SZFX" && find_numbered_effects(folder, ".xv2fx").empty());
    std::filesystem::remove_all(folder);
    std::puts("effect packs: ok");
}
