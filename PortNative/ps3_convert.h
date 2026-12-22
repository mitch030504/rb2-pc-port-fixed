// Rewrites a character's PS3 textures the way the Xbox 360 version, and so the game, stores them.
#pragma once
#include "packed_file.h"

namespace rb2::modloader {

enum class TextureUse { Character, Effect };  // the original stores the small textures of effects in plain order

// structure is the .spr part, pixels the .vram part. Throws std::runtime_error with the original's text.
void convert_ps3_textures(Bytes& structure, Bytes& pixels, TextureUse use);

}  // namespace rb2::modloader
