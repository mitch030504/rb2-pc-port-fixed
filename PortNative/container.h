// Recognizes the game's packed files (.pak, .zpak) and which console they were made for.
#pragma once
#include <filesystem>
#include <string>

#include "mod_manifest.h"

namespace rb2::modloader {

struct Container {
    Platform platform = Platform::Auto;  // X360 or Ps3; Auto when the game cannot use the file
    std::string reason;                  // as the game words it
    bool packed = false;                 // starts like a packed file
};

// Never throws. Not included: protected files, which the original decrypts first.
Container inspect_container(const std::filesystem::path& file);

}  // namespace rb2::modloader
