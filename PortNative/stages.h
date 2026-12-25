// Stages that mods add: Maps/maps.tsv with one line for each, and a folder with its three files. And songs: Music/<title>.adx,
// and props, the things that attacks use beside the fighters: Props/<number>_<any name> with the three files of a model.
#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "character_folders.h"
#include "ps3_stages.h"

namespace rb2::modloader {

struct Stage {
    uint32_t base = 0;  // the game's stage whose rules, weather and picture it has, 0 to 13
    std::string name;
    std::filesystem::path scene, indices, vertices;  // map_03.zpak, map_03_i.zpak, map_03_v.zpak
    bool large = false;                              // a file does not fit into the game's place for it
    std::optional<std::array<float, 3>> water;       // x, z and radius of the sea, from water_region.txt
    std::filesystem::path picture;                   // Thumbnails/map_<slot_id, 3 digits>.png or .jpg beside maps.tsv, or empty
};

// Looks in Modloader/Maps and in the unpacked .rb2mod files. What cannot be used is in `diagnostics`. Stages from the PS3 game need `disc`; they are
// converted once, to Modloader/Cache/PS3Maps.
std::vector<Stage> find_stages(const std::filesystem::path& modloader, std::vector<Diagnostic>& diagnostics, const DiscFile& disc = {});

// In Modloader/Music and in the unpacked .rb2mod files, by title.
std::vector<std::filesystem::path> find_songs(const std::filesystem::path& modloader, std::vector<Diagnostic>& diagnostics);

// By number: the _s, _i and _v file. The game has 100 to 107: chocolate, rock, two ghosts, trunk, capsule, ring, spear. In Modloader/Props, in the
// unpacked .rb2mod files, and in the folders of characters.
using Props = std::map<uint32_t, std::array<std::filesystem::path, 3>>;
Props find_props(const std::filesystem::path& modloader, std::vector<Diagnostic>& diagnostics);

}  // namespace rb2::modloader
