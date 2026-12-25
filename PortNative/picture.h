// Pictures that mods bring: PNG and JPG.
#pragma once
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <utility>

#include "packed_file.h"

namespace rb2::modloader {

// The picture scaled to width x height pixels: alpha, red, green, blue. Throws std::runtime_error.
Bytes read_picture(const std::filesystem::path& path, uint32_t width, uint32_t height);

// Width and height. Throws std::runtime_error.
std::pair<uint32_t, uint32_t> picture_size(const std::filesystem::path& path);

// By its ending.
bool is_picture(const std::filesystem::path& path);

// All pictures in a folder of the mod in `root` and in the folders there, by name: small letters, without ending.
std::map<std::string, std::filesystem::path> pictures_in(const std::filesystem::path& folder, const std::filesystem::path& root);

// The picture `name` (without ending) in a folder of the mod in `root`; empty when there is none.
std::filesystem::path find_picture(const std::filesystem::path& folder, std::string_view name, const std::filesystem::path& root);

}  // namespace rb2::modloader
