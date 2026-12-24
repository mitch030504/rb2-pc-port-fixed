// PNG pictures that mods bring.
#pragma once
#include <filesystem>

#include "packed_file.h"

namespace rb2::modloader {

// The picture scaled to width x height pixels: alpha, red, green, blue. Throws std::runtime_error.
// shortcut: 8 or 16 bits per colour and not interlaced, which is what drawing programs save unless told otherwise.
Bytes read_png(const std::filesystem::path& path, uint32_t width, uint32_t height);

}  // namespace rb2::modloader
