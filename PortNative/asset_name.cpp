#include "asset_name.h"

#include <algorithm>
#include <charconv>
#include <vector>

#include "paths.h"

namespace rb2::modloader {
namespace {

std::optional<uint32_t> number(const std::string& text, size_t shortest, size_t longest) {
    uint32_t value = 0;
    const char* end = text.data() + text.size();
    if (text.size() < shortest || text.size() > longest || !std::ranges::all_of(text, [](char c) { return c >= '0' && c <= '9'; })) return std::nullopt;
    auto [stop, error] = std::from_chars(text.data(), end, value);
    return error == std::errc() && stop == end ? std::optional(value) : std::nullopt;
}

Component component(const std::string& text) {
    return text == "i" ? Component::I : text == "s" ? Component::S : text == "v" ? Component::V : text == "m" ? Component::M : Component::None;
}

// 304_any_name_1p_i, 304_any_name_d_1p_i, 304_any_name_1p_x360_i
std::optional<AssetName> model_name(const std::vector<std::string>& parts) {
    AssetName name;
    const auto id = number(parts[0], 3, 3);
    name.component = component(parts.back());
    size_t at = parts.size() - 2;
    if (parts[at] == "pc" || parts[at] == "x360" || parts[at] == "ps3") --at;
    if (!id || name.component == Component::None || at < 2 || !parts[at].ends_with('p')) return std::nullopt;
    name.number = *id;
    name.costume = number(parts[at].substr(0, parts[at].size() - 1), 1, SIZE_MAX);
    name.damaged = parts[at - 1] == "d";
    if (!name.costume || *name.costume == 0 || (name.damaged && at < 3)) return std::nullopt;
    return name;
}

}  // namespace

bool is_packed_name(const std::string& file) {
    const std::string small = lower(file);
    return small.ends_with(".pak") || small.ends_with(".zpak");
}

std::string without_index(const std::string& name) {
    return name.size() > 8 && name[6] == '_' && name[7] == '_' && number(name.substr(0, 6), 6, 6) ? name.substr(8) : name;
}

std::string game_name(const std::string& name) {
    std::string result = lower(without_index(name));
    for (const std::string platform : {"_ps3_", "_x360_", "_pc_"})
        for (size_t at = 0; (at = result.find(platform, at)) != std::string::npos; ++at) result.replace(at, platform.size(), "_");
    return result;
}

std::optional<AssetName> parse_asset_name(std::string file) {
    file = without_index(lower(file.substr(file.find_last_of("/\\") + 1)));
    if (file.ends_with(".zpak")) file.resize(file.size() - 5);
    else if (file.ends_with(".pak")) file.resize(file.size() - 4);

    std::vector<std::string> parts;
    for (size_t from = 0, to = 0; to != std::string::npos; from = to + 1) parts.push_back(file.substr(from, (to = file.find('_', from)) - from));
    const size_t count = parts.size();
    if (count < 4) return std::nullopt;

    const auto begins = [&](const char* a, const char* b) { return parts[0] == a && parts[1] == b; };
    const Component last = component(parts.back());
    AssetName name;
    name.component = last;
    const auto found = [&](AssetKind kind, std::optional<uint32_t> id) {
        name.kind = kind;
        name.number = id.value_or(0);
        return id.has_value();
    };
    if (count == 4) {
        const auto id = number(parts[2], 3, 3);
        if (begins("operate", "character") && last == Component::M && found(AssetKind::Operation, id)) return name;
        if (begins("effect", "chara") && last == Component::V && found(AssetKind::Effect, id)) return name;
        if (begins("character", "face") && (last == Component::S || last == Component::V) && found(AssetKind::Face, id)) return name;
    } else if (count == 5) {
        if (begins("se", "chara") && last == Component::M && found(AssetKind::Reaction, number(parts[3], 3, 3))) {
            name.language = parts[2];
            return name;
        }
        if (begins("effect", "aura") && parts[2] == "type" && (last == Component::M || last == Component::V) && found(AssetKind::Aura, number(parts[3], 1, 3))) return name;
        name.attack = number(parts[4], 2, 2);
        if (begins("operate", "blast") && parts[2] == "chara" && name.attack && *name.attack < 28 && found(AssetKind::BlastOperation, number(parts[3], 3, 3))) return name;
    } else if (count == 6) {
        name.attack = number(parts[4], 2, 2);  // the game's own files have both spellings
        if ((begins("effect", "blast") || begins("ffect", "blast")) && parts[2] == "chara" && name.attack && *name.attack < 28 && (last == Component::I || last == Component::V) &&
            found(AssetKind::BlastEffect, number(parts[3], 3, 3)))
            return name;
    }
    return model_name(parts);
}

}  // namespace rb2::modloader
