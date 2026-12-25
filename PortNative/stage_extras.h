// What a stage brings beside its three files:
// - pictures (.png, .jpg) in the place of textures: Textures/<name>.png, or <name>__tx2d_<number>.png for one of several with the same name;
// - vertices beyond the console's room: vertex_streams.bin, and vertex_streams.tsv with the name, position and size of each list.
#pragma once
#include <filesystem>

namespace rb2::modloader {

// If the folder has some, writes copies of the files with them to `cache` and changes the paths to those. Throws std::runtime_error.
void apply_stage_extras(std::filesystem::path& scene, std::filesystem::path& indices, std::filesystem::path& vertices, const std::filesystem::path& folder, const std::filesystem::path& cache);

}  // namespace rb2::modloader
