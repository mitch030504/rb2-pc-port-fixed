// Items for Ultimate Customize from mods: UltimateCustomize/{Categories,Items,Characters}, as in the original port.
#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "character_folders.h"

namespace rb2::modloader {

struct StatusEffect {  // like a row of the game's own table
    uint32_t operation = 0;  // whose effects the masks take away: 0 the opponent's, 1 the own ones and the opponent's
    uint32_t group = 0;
    std::optional<uint32_t> condition;
    struct Change {
        uint32_t value;
        int32_t amount;
    };
    std::vector<Change> changes;
    std::array<uint32_t, 12> masks{};
};

struct UltimateItem {
    static constexpr uint32_t kGameItems = 378;
    uint32_t slot = 0;  // the game's row that it takes; its own one if it is a hidden item of the game
    std::string key, name, description;
    uint32_t category = 0;  // one of the game's nine
    int32_t cost = 0;
    std::array<int32_t, 4> scores{};  // melee, ki, defense, super
    std::array<uint32_t, 12> masks{};  // effects of the game
    std::vector<StatusEffect> effects;
    std::vector<uint32_t> conflicts;  // slots
    bool acquired = true, selectable = true, of_game = false;
};

struct UltimateRules {  // for a character of the game
    uint32_t character = 0;
    std::optional<uint32_t> points;
    std::vector<uint32_t> blocked;  // slots
};

struct UltimateItems {
    std::vector<UltimateItem> items;  // in the order of the menu
    std::vector<UltimateRules> rules;
};

// `slots` is a file that remembers which item has which row, because the game saves the numbers of the rows.
UltimateItems find_ultimate_items(const std::filesystem::path& modloader, const std::filesystem::path& slots, std::vector<Diagnostic>& diagnostics);

}  // namespace rb2::modloader
