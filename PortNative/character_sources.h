// Where every part of an added character comes from: a character of the base game, or files in the mod's own folder.
#pragma once
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "character_config.h"

namespace rb2::modloader {

struct PartSource {
    std::optional<uint32_t> base;                // number of the base game character; for local files, whose layout they follow
    std::optional<std::filesystem::path> local;  // file or folder inside the mod
    bool aura_type = false;                      // base is an aura type (auras/000 to auras/025), not a character
};

struct PartSources {
    PartSource model, parameters, moveset, attacks, aura, character_select, hud, name, voice, reaction;
};

struct CharacterSources {
    std::optional<uint32_t> extends;  // supplies what neither the form nor the character names
    PartSources character;
    std::vector<PartSources> forms;  // only what the form names itself, same order as CharacterConfig::forms
};

struct SourceError : std::runtime_error {
    SourceError(const char* status, const std::string& message, std::filesystem::path path) : std::runtime_error(message), status(status), path(std::move(path)) {}
    const char* status;
    std::filesystem::path path;
};

// Throws SourceError with the status, message and path the game writes to modloader.log.
CharacterSources find_sources(const CharacterConfig& config, const std::filesystem::path& folder);

}  // namespace rb2::modloader
