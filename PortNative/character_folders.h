// Goes through all mod folders and decides which ones can be used: names, IDs, duplicates, settings and what a character is made of.
// Which mod gets which ID is decided in character_registry.h.
#pragma once
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "packed_file.h"
#include "character_archives.h"
#include "character_config.h"
#include "character_sources.h"
#include "mod_manifest.h"

namespace rb2::modloader {

struct Diagnostic {
    std::string status, mod, message;
    std::filesystem::path path;
};

struct AcceptedMod {
    std::filesystem::path folder;
    ModManifest manifest;
    std::optional<CharacterConfig> config;         // set when the folder holds a character of its own
    std::optional<CharacterSources> sources;       // set together with an accepted character's config
    CharacterArchives archives;                    // of the forms
    std::optional<std::filesystem::path> content;  // folder with files that replace the game's
    std::vector<std::filesystem::path> files;      // the usable ones in it
};

struct Replacement {
    std::string mod;
    std::filesystem::path path;
};

struct ModFolders {
    std::vector<AcceptedMod> mods;
    std::map<std::string, Replacement> replacements;  // by the game's name for the file, "304_goku_1p_i.pak"
    std::vector<Diagnostic> diagnostics;  // in the order of modloader.log
};

// `disc` gives files of the game's archive of characters; attacks from the PS3 game need it.
ModFolders scan_mod_folders(const std::filesystem::path& modloader, const DiscFile& disc = {});

}  // namespace rb2::modloader
