// Finds the archives in an added character's own folders and checks that each set is complete.
#pragma once
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "asset_name.h"
#include "character_config.h"
#include "character_sources.h"

namespace rb2::modloader {

struct LocalArchive {
    uint32_t form = 0;  // id of the form
    AssetName name;
    std::filesystem::path path;
};

struct LocalVoice {
    uint32_t form = 0;
    std::string name;  // game_name() of the file
    std::filesystem::path path;
};

struct CharacterArchives {
    std::vector<LocalArchive> archives;
    std::vector<LocalVoice> voices;
};

// These replace the paths of files made for the PS3 by those of converted copies. `form` is its position in the list.
// They throw std::runtime_error if the files cannot be used.
using PrepareFile = std::function<void(std::filesystem::path& file, size_t form)>;
struct PrepareFiles {
    PrepareFile model;
    std::function<void(std::filesystem::path& operation, std::filesystem::path& pixels, size_t form)> moveset;
    std::function<void(std::filesystem::path& operation, std::filesystem::path& ioram, std::filesystem::path& pixels, size_t form, uint32_t attack)> attack;
};

// Throws SourceError, like find_sources.
CharacterArchives find_archives(const CharacterConfig& config, const CharacterSources& sources, const std::filesystem::path& folder, const PrepareFiles& prepare);

// For a character without forms that takes nothing from the base game: everything it needs must be in this one folder.
// Throws SourceError.
std::vector<LocalArchive> find_independent_archives(const std::filesystem::path& folder, uint32_t id, const std::vector<uint32_t>& costumes, const PrepareFile& prepare);

}  // namespace rb2::modloader
