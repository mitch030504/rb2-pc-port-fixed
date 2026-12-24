#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "character_folders.h"
#include "packed_file.h"

namespace rb2::modloader {

// A named value in a row of one of the game's tables.
struct RowField {
    enum Type : uint8_t { kU8, kU16, kU32, kS8, kS16, kS32, kFloat };
    std::string name;
    uint32_t at;
    Type type;
};

// A row of a table from a mod: a file with its bytes, or .json: `source_id` is the row that everything not named comes from (`source` if it is
// left out), `bytes` the whole row, `fields` have names, `patches` have places. `row` is the size, and `table` the game's rows without a head.
// Throws std::exception.
std::vector<uint8_t> read_row(const std::filesystem::path& file, std::span<const uint8_t> table, size_t row, std::span<const RowField> fields, std::optional<uint32_t> source);

// What mods change in the tables of the fight: single rows in <folder>/Resident/<table>/<row>.json or .bin, or for tables without rows of one
// size <folder>/Resident/<table>.json or .bin. The first folder with a row has it. `tables` is operate_resident_param.
void change_resident_tables(PackedFile& tables, const std::vector<std::filesystem::path>& folders, std::vector<Diagnostic>& diagnostics);

}  // namespace rb2::modloader
