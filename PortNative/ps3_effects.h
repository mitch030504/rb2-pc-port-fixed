// Converts the PS3 files of an added character's moveset and attacks. Unlike the textures of the character itself, the effects
// are packed files inside packed files: archive -> effect package -> one package per effect -> .spr, with all pixels in the _v archive.
#pragma once
#include <filesystem>

#include "packed_file.h"

namespace rb2::modloader {

// Both return false if the game can use the files as they are. Otherwise they write converted copies to `cache` and change
// the paths to those. They throw std::runtime_error with the original's text.

// operate_character_NNN_m and effect_chara_NNN_v
bool convert_ps3_moveset(std::filesystem::path& operation, std::filesystem::path& pixels, const std::filesystem::path& cache);

// operate_blast_chara_NNN_XX and effect_blast_chara_NNN_XX_i and _v. The attack's program is for the PS3's processor, so it is taken from
// the base game's attack of the same name: from `disc`, or without one from the folder `retail`, as in the original.
bool convert_ps3_attack(std::filesystem::path& operation, std::filesystem::path& ioram, std::filesystem::path& pixels, const std::filesystem::path& retail,
                        const DiscFile& disc, const std::filesystem::path& cache);

}  // namespace rb2::modloader
