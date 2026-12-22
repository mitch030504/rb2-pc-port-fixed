// mod.toml: the older description of a mod folder, from before character.json.
#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace rb2::modloader {

enum class ModKind : uint8_t { Override, Addon, Transformation, Costume };
enum class Platform : uint8_t { Auto, Pc, X360, Ps3 };
enum class ContentMode : uint8_t { Legacy, Composed, Independent };

// Numbers that are missing, negative, too large or not a number stay empty; the game does not complain about them.
struct ManifestCharacter {
    using Id = std::optional<uint32_t>;
    Id requested_id, clone_from_id, presentation_template_id, base_character_id, form_id, costume_id, clone_from_costume_id;
    std::string name;
    ContentMode content_mode = ContentMode::Legacy;
    Id bootstrap_source_id, skill_bootstrap_source_id, parameter_source_id;
    std::optional<std::string> parameter_record, attack_root;  // paths inside the mod folder
    Id moveset_source_id, portrait_source_id, battle_portrait_source_id, name_source_id, attack_parameter_source_id, blast_source_id, voice_source_id,
        reaction_source_id, aura_source_id, aura_character_source_id;
    std::vector<uint32_t> costumes;
};

struct ModManifest {
    std::string id, name, version = "0.0.0";
    ModKind kind = ModKind::Override;
    bool enabled = true;
    int32_t priority = 0;
    Platform platform = Platform::Auto;
    std::string content_root = "content";
    ManifestCharacter character;
};

// Throws std::runtime_error with the message the game writes to modloader.log.
ModManifest read_mod_manifest(const std::filesystem::path& file);

}  // namespace rb2::modloader
