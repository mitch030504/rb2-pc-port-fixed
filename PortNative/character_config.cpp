#include "character_config.h"

#include <algorithm>
#include <charconv>
#include <initializer_list>
#include <set>
#include <stdexcept>
#include <string_view>

#include "third_party/nlohmann/json.hpp"

#include "mod_file.h"

namespace rb2::modloader {
namespace {

using nlohmann::json;
using Error = std::runtime_error;
using Names = std::initializer_list<std::string_view>;

constexpr uint64_t kAny32 = 0xffffffff;

void check_object(const json& value, Names allowed, const std::string& where) {
    if (!value.is_object()) throw Error(where + " must be an object");
    for (const auto& [key, ignored] : value.items())
        if (std::ranges::find(allowed, key) == allowed.end()) throw Error(where + " contains unknown field: " + key);
}

bool is_number(const json& object, const char* key, uint64_t max) {
    auto it = object.find(key);
    return it != object.end() && it->is_number_unsigned() && it->get<uint64_t>() <= max;
}

uint32_t number(const json& object, const char* key, uint64_t max, const std::string& where) {
    if (!is_number(object, key, max))
        throw Error(where + "." + key + (max == kAny32 ? " must be an unsigned 32-bit integer" : " must be an unsigned integer from 0 through " + std::to_string(max)));
    return object[key].get<uint32_t>();
}

std::optional<uint32_t> optional_number(const json& object, const char* key, uint64_t max, const std::string& where) {
    if (!object.contains(key)) return std::nullopt;
    return number(object, key, max, where);
}

bool stays_inside(std::string_view path) {
    if (path.empty() || path.find('\\') != path.npos) return false;
    for (size_t start = 0; start <= path.size();) {
        const size_t end = std::min(path.find('/', start), path.size());
        const std::string_view part = path.substr(start, end - start);
        if (part.empty() || part == "." || part == "..") return false;
        start = end + 1;
    }
    return true;
}

ContentReference parse_reference(std::string_view text) {
    if (text.starts_with("rb2:")) {
        text.remove_prefix(4);
        bool good = stays_inside(text) && std::ranges::all_of(text, [](char c) {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || c == '-' || c == '.' || c == '/' || c == '_';
        });
        if (!good) throw Error("rb2 reference uses an invalid catalog key");
        return {false, std::string(text)};
    }
    if (text.starts_with("local:")) {
        text.remove_prefix(6);
        // The game lets "local:C:/x" through, which on Windows leaves the folder; no file name there can hold a colon.
        if (!stays_inside(text) || text.find(':') != text.npos) throw Error("local reference must remain inside the character folder");
        return {true, std::string(text)};
    }
    throw Error("content reference must begin with rb2: or local:");
}

// `where` goes in front of the key: "" for the character, "forms[2]." for a form.
OptionalReference reference(const json& object, const char* key, const std::string& where = "") {
    auto it = object.find(key);
    if (it == object.end()) return std::nullopt;
    const std::string outer = where.empty() ? "" : where + key + ": ";  // the game names the key twice inside a form
    if (!it->is_string()) throw Error(outer + key + " must be a content reference string");
    try {
        return parse_reference(it->get<std::string>());
    } catch (const Error& error) {
        throw Error(outer + key + ": " + error.what());
    }
}

UiReferences parse_ui(const json& value, const std::string& name, const std::string& where) {
    check_object(value, {"character_select", "hud", "name"}, name);
    return {reference(value, "character_select", where), reference(value, "hud", where), reference(value, "name", where)};
}

AudioReferences parse_audio(const json& value, const std::string& name, const std::string& where) {
    check_object(value, {"voice", "voice_layout", "reaction"}, name);
    return {reference(value, "voice", where), reference(value, "voice_layout", where), reference(value, "reaction", where)};
}

uint32_t destination(const json& branch, std::set<uint32_t>& seen, const std::string& list, const std::string& where) {
    uint32_t id = number(branch, "destination_id", 999, where);
    if (id == 100) throw Error(where + ".destination_id uses 100, which is the empty-slot sentinel");
    if (!seen.insert(id).second) throw Error(list + " contains a duplicate destination_id");
    return id;
}

const json& branch_list(const json& object, const std::string& name) {
    const json& list = object["branches"];
    if (!list.is_array() || list.size() > 4) throw Error(name + " must be an array with at most 4 branches");
    return list;
}

Fusion parse_fusion(const json& value, const std::string& name) {
    check_object(value, {"trigger_partner_id", "visual_partner_id", "branches"}, name);
    Fusion fusion;
    fusion.trigger_partner_id = optional_number(value, "trigger_partner_id", 999, name);
    fusion.visual_partner_id = optional_number(value, "visual_partner_id", 999, name);
    if (value.contains("branches")) {
        const std::string list = name + ".branches";
        std::set<uint32_t> seen;
        for (const json& branch : branch_list(value, list)) {
            const std::string where = list + "[" + std::to_string(fusion.branches.size()) + "]";
            check_object(branch, {"destination_id", "ki_cost", "animation"}, where);
            const uint32_t id = destination(branch, seen, list, where), ki = number(branch, "ki_cost", 255, where);
            fusion.branches.push_back({id, ki, number(branch, "animation", 255, where)});
        }
    }
    return fusion;
}

Transformer parse_transformer(const json& value, const std::string& name) {
    check_object(value, {"effect", "partner_id", "branches", "fusion"}, name);
    Transformer result;
    result.effect = optional_number(value, "effect", 11, name);
    result.partner_id = optional_number(value, "partner_id", 255, name);
    if (value.contains("branches")) {
        const std::string list = name + ".branches";
        std::set<uint32_t> seen, slots;
        for (const json& entry : branch_list(value, list)) {
            const std::string where = list + "[" + std::to_string(result.branches.size()) + "]";
            check_object(entry, {"slot", "destination_id", "ki_cost", "animation", "state", "start_voice", "arrival_voice", "start_face", "arrival_face"}, where);
            TransformBranch branch;
            branch.destination_id = destination(entry, seen, list, where);
            branch.slot = optional_number(entry, "slot", 3, where);
            if (branch.slot && !slots.insert(*branch.slot).second) throw Error(list + " contains a duplicate slot");
            branch.ki_cost = number(entry, "ki_cost", 255, where);
            branch.animation = number(entry, "animation", 255, where);
            branch.state = number(entry, "state", 255, where);
            const std::pair<const char*, std::optional<bool>*> switches[] = {{"start_voice", &branch.start_voice}, {"arrival_voice", &branch.arrival_voice},
                                                                             {"start_face", &branch.start_face}, {"arrival_face", &branch.arrival_face}};
            for (auto [key, target] : switches) {
                if (!entry.contains(key)) continue;
                if (!entry[key].is_boolean()) throw Error(where + "." + key + " must be true or false");
                *target = entry[key].get<bool>();
            }
            result.branches.push_back(branch);
        }
    }
    if (value.contains("fusion")) result.fusion = parse_fusion(value["fusion"], name + ".fusion");
    return result;
}

std::vector<Preset> parse_presets(const json& value, const std::string& name) {
    if (!value.is_array() || value.size() != 4) throw Error(name + " must contain exactly 4 preset objects");
    std::vector<Preset> presets;
    for (const json& entry : value) {
        const std::string where = name + "[" + std::to_string(presets.size()) + "]";
        check_object(entry, {"name", "items", "skills", "spent_points"}, where);
        Preset preset;
        auto text = entry.find("name");
        if (text == entry.end() || !text->is_string() || text->get_ref<const std::string&>().empty() || text->get_ref<const std::string&>().size() > 64)
            throw Error(where + ".name must contain 1 through 64 characters");
        preset.name = *text;
        auto items = entry.find("items");
        if (items == entry.end() || !items->is_array() || items->size() != 10) throw Error(where + ".items must contain exactly 10 entries");
        auto skills = entry.find("skills");
        if (skills == entry.end() || !skills->is_array() || skills->size() != 5) throw Error(where + ".skills must contain exactly 5 IDs");
        for (size_t i = 0; i < 10; i++) {
            const json& item = (*items)[i];
            if (item.is_null()) continue;
            uint64_t id = item.is_number_unsigned() ? item.get<uint64_t>() : UINT64_MAX;
            if (id > kAny32 || (id > 377 && id < 384))
                throw Error(where + ".items[" + std::to_string(i) + "] must be null, a retail item ID 0..377, or a native item ID >=384; IDs 378..383 are reserved retail bitset padding");
            preset.items[i] = uint32_t(id);
        }
        for (size_t i = 0; i < 5; i++) {
            const json& skill = (*skills)[i];
            if (!skill.is_number_unsigned() || skill.get<uint64_t>() > kAny32)
                throw Error(where + ".skills[" + std::to_string(i) + "] must be an unsigned 32-bit skill ID");
            preset.skills[i] = skill;
        }
        preset.spent_points = optional_number(entry, "spent_points", kAny32, where);
        presets.push_back(std::move(preset));
    }
    return presets;
}

PowerBattleCosts parse_power_battle(const json& value, const std::string& name) {
    check_object(value, {"default", "custom_1", "custom_2", "custom_3"}, name);
    PowerBattleCosts costs;
    costs.standard = number(value, "default", kAny32, name);
    const char* keys[] = {"custom_1", "custom_2", "custom_3"};
    for (size_t i = 0; i < 3; i++) costs.custom[i] = optional_number(value, keys[i], kAny32, name);
    return costs;
}

// Reads {"1": "text", ...}: costume numbers 1 to 99.
std::map<uint32_t, std::string> costume_texts(const json& value, const std::string& error, auto&& accept) {
    std::map<uint32_t, std::string> texts;
    for (const auto& [key, text] : value.items()) {
        uint32_t costume = 0;
        auto [end, problem] = std::from_chars(key.data(), key.data() + key.size(), costume);
        if (problem != std::errc() || end != key.data() + key.size() || costume < 1 || costume > 99 || !text.is_string() || !accept(text.template get_ref<const std::string&>()))
            throw Error(error);
        if (!text.template get_ref<const std::string&>().empty()) texts[costume] = text;
    }
    return texts;
}

std::vector<uint32_t> costume_list(const json& value, uint32_t max, const std::string& bad_id, const std::string& not_unique) {
    std::vector<uint32_t> ids;
    for (const json& id : value) {
        if (!id.is_number_unsigned() || id.get<uint64_t>() < 1 || id.get<uint64_t>() > max) throw Error(bad_id);
        ids.push_back(id);
    }
    std::ranges::sort(ids);
    if (std::ranges::adjacent_find(ids) != ids.end()) throw Error(not_unique);
    return ids;
}

Form parse_form(const json& value, size_t index, uint32_t version, const std::vector<Form>& earlier) {
    const std::string name = "forms[" + std::to_string(index) + "]", where = name + ".";
    check_object(value, {"id", "presentation_id", "name", "model", "parameters", "moveset", "attacks", "aura", "aura_layout", "ui", "audio", "costumes",
                         "transformer", "presets", "power_battle", "selection_rules", "costume_names", "costume_shaders", "select_tab"}, name);
    Form form;
    form.id = number(value, "id", version > 2 ? 999 : 4, name);
    if (std::ranges::find(earlier, form.id, &Form::id) != earlier.end()) throw Error("forms contains a duplicate form id");
    auto text = value.find("name");
    if (text == value.end() || !text->is_string() || text->get_ref<const std::string&>().empty() || text->get_ref<const std::string&>().size() > 128)
        throw Error(where + "name must contain 1 through 128 characters");
    form.name = *text;

    for (const char* key : {"transformer", "presets", "power_battle", "selection_rules"}) {
        if (!value.contains(key)) continue;
        const std::string_view part = key;
        if (version != 4) throw Error(where + key + " requires schema_version 4");
        const json& inner = value[key];
        if (part == "transformer") form.transformer = parse_transformer(inner, where + key);
        if (part == "presets") form.presets = parse_presets(inner, where + key);
        if (part == "power_battle") form.power_battle = parse_power_battle(inner, where + key);
        if (part == "selection_rules") {
            check_object(inner, {"category_mask"}, where + key);
            if (!is_number(inner, "category_mask", 2047)) throw Error(where + key + ".category_mask must be an unsigned 11-bit mask (0..2047)");
            form.category_mask = inner["category_mask"].get<uint32_t>();
        }
    }
    form.presentation_id = optional_number(value, "presentation_id", 255, name);
    form.model = reference(value, "model", where);
    form.moveset = reference(value, "moveset", where);
    form.parameters = reference(value, "parameters", where);
    form.attacks = reference(value, "attacks", where);
    form.aura = reference(value, "aura", where);
    form.aura_layout = reference(value, "aura_layout", where);
    if (value.contains("ui")) form.ui = parse_ui(value["ui"], where + "ui", where + "ui.");
    if (value.contains("audio")) form.audio = parse_audio(value["audio"], where + "audio", where + "audio.");

    if (auto names = value.find("costume_names"); names != value.end()) {
        if (!names->is_object()) throw Error(where + "costume_names must be an object of costume number -> name");
        form.costume_names = costume_texts(*names, where + "costume_names needs costume numbers 1 through 99 with names of at most 64 characters",
                                           [](const std::string& s) { return s.size() <= 64; });
    }
    if (auto shaders = value.find("costume_shaders"); shaders != value.end()) {
        if (!shaders->is_object()) throw Error(where + "costume_shaders must be an object of costume number -> \"rb1\" / \"rb2\"");
        form.costume_shaders = costume_texts(*shaders, where + "costume_shaders needs costume numbers 1 through 99 with \"rb1\", \"rb2\", \"sz\" or \"rb1_sz\"",
                                             [](const std::string& s) { return s == "rb1" || s == "rb2" || s == "sz" || s == "rb1_sz"; });
    }
    if (auto tab = value.find("select_tab"); tab != value.end()) {
        if (!tab->is_string() || tab->get_ref<const std::string&>().size() > 16) throw Error(where + "select_tab must be a short name (\"RB1\")");
        form.select_tab = *tab;
    }
    if (auto costumes = value.find("costumes"); costumes != value.end()) {
        if (!costumes->is_array() || costumes->empty() || costumes->size() > 32) throw Error(where + "costumes must contain 1 through 32 IDs");
        form.costumes = costume_list(*costumes, 99, "form costume IDs must be from 1 through 99", "form costume IDs must be unique");
    }
    return form;
}

}  // namespace

CharacterConfig read_character_config(const std::filesystem::path& file) {
    std::istringstream in = open_mod_file(file);
    if (!in) throw Error("character.json could not be opened");
    json root;
    try {
        root = json::parse(in);
    } catch (const json::exception& error) {
        throw Error(std::string("character.json parse error: ") + error.what());
    }
    check_object(root, {"$schema", "schema_version", "id", "name", "extends", "parameters", "moveset", "attacks", "aura", "aura_layout", "costumes", "skills",
                        "ultimate", "ui", "audio", "ultimate_customize", "forms"}, "character.json");

    CharacterConfig config;
    if (!is_number(root, "schema_version", 4) || root["schema_version"] == 0) throw Error("schema_version must be the unsigned integer 1, 2, 3 or 4");
    config.schema_version = root["schema_version"];
    const uint32_t version = config.schema_version;
    if (!is_number(root, "id", 999)) throw Error("id must be an unsigned integer from 0 through 999");
    config.id = root["id"];
    auto name = root.find("name");
    if (name == root.end() || !name->is_string() || name->get_ref<const std::string&>().empty() || name->get_ref<const std::string&>().size() > 128)
        throw Error("name must contain 1 through 128 characters");
    config.name = *name;
    config.extends = reference(root, "extends");
    config.moveset = reference(root, "moveset");
    config.parameters = reference(root, "parameters");
    config.attacks = reference(root, "attacks");
    config.aura = reference(root, "aura");
    config.aura_layout = reference(root, "aura_layout");
    config.ultimate = reference(root, "ultimate");

    if (auto limits = root.find("ultimate_customize"); limits != root.end()) {
        if (version != 4) throw Error("ultimate_customize requires schema_version 4");
        check_object(*limits, {"base_point_limit"}, "ultimate_customize");
        config.base_point_limit = number(*limits, "base_point_limit", 0x7fffffff, "ultimate_customize");
    }
    if (auto costumes = root.find("costumes"); costumes != root.end()) {
        if (version != 1) throw Error("top-level costumes is only valid for schema_version 1; schema_version 2, 3 and 4 declare costumes inside each form");
        if (!costumes->is_array() || costumes->empty() || costumes->size() > 8) throw Error("costumes must contain 1 through 8 costume IDs");
        config.costumes = costume_list(*costumes, 8, "costume IDs must be from 1 through 8", "costume IDs must be unique");
    }
    if (auto skills = root.find("skills"); skills != root.end()) {
        if (!skills->is_array() || skills->size() > 64) throw Error("skills must be an array with at most 64 references");
        for (const json& skill : *skills) {
            if (!skill.is_string()) throw Error("skills entries must be content reference strings");
            try {
                config.skills.push_back(parse_reference(skill.get<std::string>()));
            } catch (const Error& error) {
                throw Error("skills[" + std::to_string(config.skills.size()) + "]: " + error.what());
            }
        }
    }
    if (root.contains("ui")) config.ui = parse_ui(root["ui"], "ui", "");
    if (root.contains("audio")) config.audio = parse_audio(root["audio"], "audio", "");

    auto forms = root.find("forms");
    if (forms == root.end()) {
        if (version != 1) throw Error("schema_version 2, 3 and 4 require forms");
        return config;
    }
    if (version == 1) throw Error("forms requires schema_version 2, 3 or 4");
    if (!forms->is_array() || forms->empty() || forms->size() > 20) throw Error("forms must contain 1 through 20 form objects");
    for (const json& form : *forms) config.forms.push_back(parse_form(form, config.forms.size(), version, config.forms));
    if (version == 2) {
        auto base = std::ranges::find(config.forms, 0u, &Form::id);
        if (base == config.forms.end()) throw Error("forms must include base form id 0");
        std::ranges::sort(config.forms, {}, &Form::id);
    } else if (config.forms[0].id != config.id) {
        throw Error("schema_version 3 and 4 require the first form id to equal the top-level character id");
    }
    return config;
}

}  // namespace rb2::modloader
