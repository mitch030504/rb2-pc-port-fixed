// Turns a character model from Xenoverse 2 (.xv2char, made by the original's converter) into one of the game's own.
#pragma once
#include <string>
#include <vector>

#include "packed_file.h"

namespace rb2::modloader {

// `structure` (.spr), `vertices` (.ioram) and `pixels` (.vram) are the model that the file goes with; they become the new one. It keeps that model's
// bones and names, because the game's movements need them. Returns what is lost, for the log. Throws std::runtime_error.
std::vector<std::string> convert_xv2_model(const Bytes& file, Bytes& structure, Bytes& vertices, Bytes& pixels);

}  // namespace rb2::modloader
