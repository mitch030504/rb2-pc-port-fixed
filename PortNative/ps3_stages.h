// Converts the files of a stage made for the PS3 version. What the PS3 cannot give, the programs of its shaders, comes from the game's own stages.
#pragma once
#include <filesystem>
#include <functional>
#include <string>

#include "packed_file.h"

namespace rb2::modloader {

// Gives a file of the game's own archive of stages, such as "map_03_i.zpak", or throws std::runtime_error.
using DiscFile = std::function<Bytes(const std::string& name)>;

// map_NN, map_NN_i and map_NN_v; `base` is the game's stage with this number. Returns false if they are not from the PS3. Otherwise writes converted
// copies to `cache` and changes the paths to those. `own_light`: with the light of the game's stage in place of the mod's, as import_mode "paired" wants.
// Throws std::runtime_error with the reason if they cannot be converted.
bool convert_ps3_stage(std::filesystem::path& scene, std::filesystem::path& indices, std::filesystem::path& vertices, uint32_t base, bool own_light, const DiscFile& disc,
                       const std::filesystem::path& cache);

}  // namespace rb2::modloader
