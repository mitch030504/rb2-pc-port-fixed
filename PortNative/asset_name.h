// What the game's archive names mean, for example "304_goku_1p_i.pak" or "000123__se_chara_us_304_m.zpak".
#pragma once
#include <cstdint>
#include <optional>
#include <string>

namespace rb2::modloader {

enum class AssetKind : uint8_t { Face, Model, Operation, Effect, Aura, Reaction, BlastOperation, BlastEffect };
enum class Component : uint8_t { None, I, S, V, M };  // the last letter of the name

struct AssetName {
    AssetKind kind = AssetKind::Model;
    uint32_t number = 0;              // character, or type of aura
    std::optional<uint32_t> costume;  // models: 1 for "1p"
    std::optional<uint32_t> attack;   // blasts: 0 to 27
    bool damaged = false;             // models: "_d_" in front of the costume
    Component component = Component::None;
    std::string language;  // reactions: "us"
};

bool is_packed_name(const std::string& file);               // ends in .pak or .zpak
std::string without_index(const std::string& name);         // "000123__a" -> "a"
std::string game_name(const std::string& name);            // the name the game looks a file up by, without platform
std::optional<AssetName> parse_asset_name(std::string file);  // with or without folders and extension

}  // namespace rb2::modloader
