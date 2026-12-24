// Rewrites PS3 textures the way the Xbox 360 version, and so the game, stores them.
#pragma once
#include "packed_file.h"
#include "ps3_files.h"

namespace rb2::modloader {

enum class TextureUse { Character, Effect, Stage };  // the original stores the small textures of effects in plain order

// Where the Xbox 360 keeps block (x, y) of a texture that is `width` blocks wide; a block is 1 << shift bytes.
size_t tiled_offset(uint32_t x, uint32_t y, uint32_t width, uint32_t shift);

// Adds a texture to `out` and writes where into its description. In `pixels` it lies as in a .dds file: all sizes one behind the other.
void add_texture(Bytes& structure, const Texture& texture, const Bytes& pixels, Bytes& out, TextureUse use);

// structure is the .spr part, pixels the .vram part. Throws std::runtime_error with the original's text.
void convert_ps3_textures(Bytes& structure, Bytes& pixels, TextureUse use);

}  // namespace rb2::modloader
