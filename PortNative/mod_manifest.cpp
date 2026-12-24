#include "mod_manifest.h"

#include <algorithm>
#include <stdexcept>
#include <string_view>

#include "third_party/toml++/toml.hpp"

#include "mod_file.h"

namespace rb2::modloader {
namespace {

using Error = std::runtime_error;

std::string required_text(const toml::table& table, std::string_view key) {
    auto text = table[key].value<std::string>();
    if (!text || text->empty()) throw Error(std::string(key) + " is required");
    return *text;
}

template <typename T>
T choice(const std::string& text, std::initializer_list<std::string_view> names, const char* error) {
    auto it = std::ranges::find(names, text);
    if (it == names.end()) throw Error(error);
    return T(it - names.begin());
}

// The game accepts "/x", which on Windows leaves the mod folder; here it is refused like the other unsafe paths.
bool stays_inside(std::string_view path) {
    if (path.empty() || path.find(':') != path.npos || std::string_view("/\\").find(path.front()) != std::string_view::npos ||
        std::string_view("/\\").find(path.back()) != std::string_view::npos) return false;
    for (size_t start = 0; start <= path.size();) {
        const size_t end = std::min(path.find_first_of("/\\", start), path.size());
        const std::string_view part = path.substr(start, end - start);
        if (part == "." || part == "..") return false;
        start = end + 1;
    }
    return true;
}

std::optional<std::string> inner_path(const toml::table& character, std::string_view key) {
    auto path = character[key].value<std::string>();
    if (path && !stays_inside(*path)) throw Error("character." + std::string(key) + " must remain inside the mod folder");
    return path;
}

ManifestCharacter read_character(const toml::table& table) {
    auto id = [&](std::string_view key) { return table[key].value<uint32_t>(); };
    ManifestCharacter c;
    c.requested_id = id("requested_id");
    c.clone_from_id = id("clone_from_id");
    c.presentation_template_id = id("presentation_template_id");
    c.base_character_id = id("base_character_id");
    c.form_id = id("form_id");
    c.costume_id = id("costume_id");
    c.clone_from_costume_id = id("clone_from_costume_id");
    c.name = table["name"].value_or(std::string());
    c.content_mode = choice<ContentMode>(table["content_mode"].value_or(std::string("legacy")), {"legacy", "composed", "independent"},
                                         "character.content_mode must be legacy, composed, or independent");
    c.bootstrap_source_id = id("bootstrap_source_id");
    c.skill_bootstrap_source_id = id("skill_bootstrap_source_id");
    c.parameter_source_id = id("parameter_source_id");
    c.parameter_record = inner_path(table, "parameter_record");
    c.attack_root = inner_path(table, "attack_root");
    c.moveset_source_id = id("moveset_source_id");
    c.portrait_source_id = id("portrait_source_id");
    c.battle_portrait_source_id = id("battle_portrait_source_id");
    c.name_source_id = id("name_source_id");
    c.attack_parameter_source_id = id("attack_parameter_source_id");
    c.blast_source_id = id("blast_source_id");
    c.voice_source_id = id("voice_source_id");
    c.reaction_source_id = id("reaction_source_id");
    c.aura_source_id = id("aura_source_id");
    c.aura_character_source_id = id("aura_character_source_id");
    if (const toml::array* costumes = table["costumes"].as_array()) {
        for (const toml::node& entry : *costumes) {
            const toml::table* costume = entry.as_table();
            auto number = costume ? (*costume)["id"].value<uint32_t>() : std::nullopt;
            if (!number || *number == 0) throw Error("character.costumes IDs must use the one-based contract");
            c.costumes.push_back(*number);
        }
        std::ranges::sort(c.costumes);
        if (std::ranges::adjacent_find(c.costumes) != c.costumes.end()) throw Error("character.costumes contains a duplicate ID");
    }
    return c;
}

void check_kind(const ModManifest& mod) {
    const ManifestCharacter& c = mod.character;
    if (mod.kind == ModKind::Costume) {
        if (!c.base_character_id || !c.form_id || !c.costume_id || c.name.empty())
            throw Error("costume requires base_character_id, form_id, costume_id, and name");
        if (*c.costume_id == 0 || c.clone_from_costume_id == 0u) throw Error("costume IDs use the one-based 1p, 2p, ... contract");
    } else if (mod.kind == ModKind::Transformation) {
        if (!c.base_character_id || !c.form_id || c.name.empty()) throw Error("transformation requires base_character_id, form_id, and name");
    } else if (mod.kind == ModKind::Addon) {
        if (!c.requested_id || c.name.empty()) throw Error("addon requires character.requested_id and character.name");
        if (c.content_mode != ContentMode::Legacy && c.costumes.empty()) throw Error("native addon requires at least one character.costumes entry");
        const std::pair<const char*, ManifestCharacter::Id> retail[] = {
            {"skill_bootstrap_source_id", c.skill_bootstrap_source_id}, {"parameter_source_id", c.parameter_source_id},
            {"attack_parameter_source_id", c.attack_parameter_source_id}, {"presentation_template_id", c.presentation_template_id},
            {"voice_source_id", c.voice_source_id}, {"reaction_source_id", c.reaction_source_id}};
        for (auto [key, id] : retail)
            if (id && *id > 99) throw Error(std::string("character.") + key + " must be a retail ID below 100");
        if (c.aura_source_id && *c.aura_source_id > 25) throw Error("character.aura_source_id must be an aura type from 0 through 25");
    }
}

}  // namespace

ModManifest read_mod_manifest(const std::filesystem::path& file) {
    std::istringstream in = open_mod_file(file);
    if (!in) throw Error("manifest could not be opened");
    toml::table root;
    try {
        root = toml::parse(in);
    } catch (const toml::parse_error& error) {
        throw Error(std::string("TOML parse error: ") + error.what());
    }
    if (root["schema_version"].value<int64_t>() != 1) throw Error("schema_version must be 1");

    ModManifest mod;
    mod.id = required_text(root, "id");
    auto letter = [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z'); };
    if (!letter(mod.id[0]) || !std::ranges::all_of(mod.id, [&](char c) { return letter(c) || c == '.' || c == '-' || c == '_'; }))
        throw Error("id uses an unsafe or unsupported format");
    mod.name = required_text(root, "name");
    mod.kind = choice<ModKind>(required_text(root, "kind"), {"override", "addon", "transformation", "costume"},
                               "kind must be override, addon, transformation, or costume");
    mod.version = root["version"].value_or(std::string("0.0.0"));
    mod.enabled = root["enabled"].value_or(true);
    const int64_t priority = root["priority"].value_or(int64_t(0));
    if (priority != int32_t(priority)) throw Error("priority is outside the supported range");
    mod.priority = int32_t(priority);
    mod.platform = choice<Platform>(root["platform"].value_or(std::string("auto")), {"auto", "pc", "x360", "ps3"}, "platform must be auto, pc, x360, or ps3");
    mod.content_root = root["content_root"].value_or(std::string("content"));
    if (!stays_inside(mod.content_root)) throw Error("content_root must remain inside the mod folder");
    if (const toml::table* character = root["character"].as_table()) mod.character = read_character(*character);
    if (root["roster"]["placement"].value_or(std::string("auto")) != "auto") throw Error("roster.placement currently supports only auto");
    check_kind(mod);
    return mod;
}

}  // namespace rb2::modloader
