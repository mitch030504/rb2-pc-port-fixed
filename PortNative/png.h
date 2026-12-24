// PNG pictures that mods bring.
#pragma once
#include <filesystem>
#include <utility>

#include "packed_file.h"

namespace rb2::modloader {

// The picture scaled to width x height pixels: alpha, red, green, blue. Throws std::runtime_error.
// shortcut: not interlaced, which is what drawing programs save unless told otherwise.
Bytes read_png(const std::filesystem::path& path, uint32_t width, uint32_t height);

// Width and height. Throws std::runtime_error.
std::pair<uint32_t, uint32_t> png_size(const std::filesystem::path& path);

}  // namespace rb2::modloader
