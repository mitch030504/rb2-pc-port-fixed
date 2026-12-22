// Unpacks the .rb2mod files of a game folder into Modloader/Cache/Rb2Mods and decides which
// character packages the game loads. This is what the game does at every start, before its window opens.
#pragma once
#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

namespace rb2::modloader {

// A folder with a character: from content/rb1/characters ("RB1") or from an unpacked .rb2mod.
struct Package {
    std::filesystem::path folder;
    std::string name;         // of the folder, "300_Name"
    std::string mod;          // cache folder of its .rb2mod, or "RB1"
    std::string replaced_by;  // why it is not loaded; empty when it is
};

struct InstallCounts {
    size_t mods = 0, unpacked = 0, reused = 0, rejected = 0, removed = 0, packages = 0, rb1_characters = 0, replaced = 0;
};

// `modloader` is the game's Modloader folder. Writes Cache/Logs/rb2mod.log.
InstallCounts install_rb2mods(const std::filesystem::path& modloader);

// Packages in the order of loading. A folder in Modloader/Characters wins over a Raging Blast 1
// character, which wins over a .rb2mod; between two .rb2mod files the first one wins.
std::vector<Package> find_packages(const std::filesystem::path& modloader);

}  // namespace rb2::modloader
