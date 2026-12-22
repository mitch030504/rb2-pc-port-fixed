// character.json: the description of an added (or edited) character, schema versions 1 to 4.
#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace rb2::modloader {

// "rb2:characters/000" (from the base game) or "local:model" (inside the character's folder).
struct ContentReference {
    bool local = false;
    std::string path;
};
using OptionalReference = std::optional<ContentReference>;

struct UiReferences {
    OptionalReference character_select, hud, name;
};

struct AudioReferences {
    OptionalReference voice, voice_layout, reaction;
};

struct FusionBranch {
    uint32_t destination_id = 0, ki_cost = 0, animation = 0;
};

struct Fusion {
    std::optional<uint32_t> trigger_partner_id, visual_partner_id;
    std::vector<FusionBranch> branches;
};

struct TransformBranch {
    std::optional<uint32_t> slot;
    uint32_t destination_id = 0, ki_cost = 0, animation = 0, state = 0;
    std::optional<bool> start_voice, arrival_voice, start_face, arrival_face;
};

struct Transformer {
    std::optional<uint32_t> effect, partner_id;
    std::vector<TransformBranch> branches;
    std::optional<Fusion> fusion;
};

struct Preset {
    std::string name;
    std::array<std::optional<uint32_t>, 10> items;
    std::array<uint32_t, 5> skills{};
    std::optional<uint32_t> spent_points;
};

struct PowerBattleCosts {
    uint32_t standard = 0;  // "default"
    std::array<std::optional<uint32_t>, 3> custom;
};

struct Form {
    uint32_t id = 0;
    std::string name;
    std::optional<uint32_t> presentation_id;
    OptionalReference model, moveset, parameters, attacks, aura, aura_layout;
    UiReferences ui;
    AudioReferences audio;
    std::optional<Transformer> transformer;
    std::vector<Preset> presets;  // none or 4
    std::optional<PowerBattleCosts> power_battle;
    std::optional<uint32_t> category_mask;  // selection_rules
    std::vector<uint32_t> costumes = {1};
    std::map<uint32_t, std::string> costume_names;
    std::map<uint32_t, std::string> costume_shaders;  // "rb1", "rb2", "sz" or "rb1_sz"
    std::string select_tab;                           // empty: the usual tab
};

struct CharacterConfig {
    uint32_t schema_version = 1, id = 0;
    std::string name;
    OptionalReference extends, parameters, moveset, attacks, aura, aura_layout, ultimate;
    std::vector<ContentReference> skills;
    UiReferences ui;
    AudioReferences audio;
    std::optional<uint32_t> base_point_limit;  // ultimate_customize
    std::vector<uint32_t> costumes;            // version 1 only; empty when not given
    std::vector<Form> forms;                   // version 2 and later
};

// Throws std::runtime_error with the message the game writes to modloader.log.
CharacterConfig read_character_config(const std::filesystem::path& file);

}  // namespace rb2::modloader
