#include "resident_tables.h"

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cmath>
#include <iterator>
#include <map>
#include <set>
#include <stdexcept>

#include "mod_file.h"
#include "paths.h"
#include "third_party/nlohmann/json.hpp"

namespace rb2::modloader {
namespace {

namespace fs = std::filesystem;
using nlohmann::json;

// The parts of operate_resident_param in their order. Those with `rows` 0 are replaced as a whole; without a name: character.json has the rows.
struct Table {
    const char* name;
    uint32_t rows, row;
    bool grows;  // the game takes rows behind its own, too
    uint32_t limit = 256;  // the numbers of rows that fit into what names them
};
constexpr std::array<Table, 31> kTables = {{
    {"animation_info", 363, 8, false, 363}, {"blur", 50, 28, false}, {"cancel", 15, 64, false}, {"", 0, 0, false}, {"common_camera", 63, 52, true},
    {"common_character", 0, 0, false}, {"common_grapple", 30, 120, true, 128}, {"common_shot", 128, 48, false}, {"vibration", 26, 44, false}, {"part_action", 111, 8, true},
    {"part_animation", 188, 156, true}, {"", 0, 0, false}, {"velocity_line", 128, 64, false}, {"part_move", 89, 40, true}, {"blast_animation", 57, 156, true},
    {"grapple_camera", 80, 52, false}, {"", 0, 0, false}, {"common_blast", 0, 0, false}, {"skill_animation", 59, 156, true}, {"skill_attack", 79, 120, true, 128},
    {"skill_effect", 32, 16, false}, {"animation_special", 22, 16, true}, {"attack_pursuit", 208, 16, true, 2048}, {"transform_in", 0, 0, false}, {"transform_loop", 0, 0, false},
    {"transform_out", 0, 0, false}, {"blast_grapple", 22, 120, true, 128}, {"concentration", 51, 80, true}, {"union_animation", 9, 156, true}, {"item_status", 385, 72, false, 385},
    {"item_lv", 63, 20, true},
}};
constexpr size_t kPartAnimation = 10;  // its rows 188 and 189 mean something else to the game
constexpr size_t kCommonBlast = 17, kTransformIn = 23, kTransformOut = 25;

const std::vector<RowField>& fields_of(size_t table) {
    static const auto all = [] {
        using enum RowField::Type;
        std::map<size_t, std::vector<RowField>> made;
        made[0] = {{"operation_flags", 0, kU16}};
        for (uint32_t i = 0; i < 32; ++i) made[2].push_back({"action_0" + std::string(i < 10 ? "0" : "") + std::to_string(i), i * 2, kU16});
        made[5] = {{"op_82202170_i16_00a", 10, kS16}, {"op_82202170_f32_00c", 12, kFloat}, {"editor_822A69C8_u32_010", 16, kU32}, {"editor_822A69C8_u32_014", 20, kU32},
                   {"op_82202A20_u16_018", 24, kU16}, {"op_82202170_i16_01c", 28, kS16}, {"op_82202170_i16_01e", 30, kS16}, {"op_82202170_i16_020", 32, kS16},
                   {"op_82202170_f32_024", 36, kFloat}, {"op_82202170_f32_028", 40, kFloat}, {"op_82202170_f32_02c", 44, kFloat}, {"motion_821A88F8_f32_040", 64, kFloat},
                   {"motion_821A8F18_f32_044", 68, kFloat}, {"op_82201718_f32_05c", 92, kFloat}, {"motion_8219F9F0_f32_07c", 124, kFloat}, {"motion_8219EB18_f32_080", 128, kFloat},
                   {"motion_8219F9F0_f32_084", 132, kFloat}, {"motion_821A1C90_f32_088", 136, kFloat}, {"motion_821A0C98_f32_08c", 140, kFloat}, {"motion_821A0C98_f32_090", 144, kFloat},
                   {"motion_821A0C98_f32_094", 148, kFloat}, {"motion_821A0C98_f32_098", 152, kFloat}, {"motion_821A0C98_f32_09c", 156, kFloat}, {"motion_821A0C98_f32_0a0", 160, kFloat},
                   {"motion_821A0C98_f32_0a4", 164, kFloat}, {"motion_821A0C98_f32_0a8", 168, kFloat}, {"motion_821A0C98_f32_0ac", 172, kFloat}, {"motion_821A0C98_f32_0b0", 176, kFloat},
                   {"state_822037A0_u8_0e8", 232, kU8}, {"state_821DD4E0_f32_0fc", 252, kFloat}, {"state_821DC618_f32_100", 256, kFloat}, {"action_821DB5B0_u8_10c", 268, kU8},
                   {"action_821DB778_u8_10d", 269, kU8}, {"action_shared_u8_10e", 270, kU8}, {"action_821DE518_u8_10f", 271, kU8}, {"action_821DBA08_u8_110", 272, kU8},
                   {"action_821BBF80_u8_112", 274, kU8}, {"action_shared_u8_113", 275, kU8}, {"action_821E74B0_u8_114", 276, kU8}, {"action_shared_u8_116", 278, kU8},
                   {"threshold_821D5348_u8_11c", 284, kU8}};
        made[29] = {{"operation_flag", 0, kU8}, {"group", 1, kS8}, {"condition_type", 2, kU16}};
        for (uint32_t i = 0; i < 5; ++i) made[29].push_back({"stat_index_" + std::to_string(i), 4 + i * 4, kS16}), made[29].push_back({"stat_amount_" + std::to_string(i), 6 + i * 4, kS16});
        for (uint32_t i = 0; i < 12; ++i) made[29].push_back({"mask_" + std::to_string(i), 24 + i * 4, kU32});
        made[30] = {{"positive_limit", 0, kS16}, {"negative_limit", 2, kS16}, {"scale_0", 4, kFloat}, {"scale_1", 8, kFloat}, {"curve_id", 12, kS32}, {"curve_parameter", 16, kFloat}};
        return made;
    }();
    static const std::vector<RowField> none;
    const auto found = all.find(table);
    return found == all.end() ? none : found->second;
}

// Three lists, each with its number of rows in front, which the game trusts.
void check_common_blast(const Bytes& data) {
    if (data.size() != 28096 || read_u32(data, 0) != 0x40000 || read_u32(data, 4) > 134 || read_u32(data, 0x2188) > 60 || read_u32(data, 0x59BC) > 128) throw std::runtime_error("it is not a table of attacks that the game can read");
}

// The movement of a transformation. The game follows its offsets without a look at the size.
void check_animation(const Bytes& data) {
    const auto need = [](bool good) { if (!good) throw std::runtime_error("it is not an animation that the game can read"); };
    const auto word = [&](size_t at) { need(at + 4 <= data.size()); return read_u32(data, at); };
    const auto inside = [&](uint64_t at, uint64_t count, uint64_t size) { need(at + count * size <= data.size()); };
    const auto name = [&](size_t at) { need(at < data.size() && data[at] && std::find(data.begin() + ptrdiff_t(at), data.end(), 0) != data.end()); };
    const float frames = std::bit_cast<float>(word(12));
    need(word(0) == 0 && word(8) == 5 && std::isfinite(frames) && frames >= 0);
    name(word(4));
    const uint32_t bones = word(16), first = word(20);
    inside(first, bones, 48);
    for (uint32_t at = first; at < first + bones * 48; at += 48) {
        name(word(at));
        // times and values of the keys for place, turn and size
        for (uint32_t kind = 0; kind < 3; ++kind) inside(word(at + 20 + kind * 4), word(at + 8 + kind * 4), 4), inside(word(at + 32 + kind * 4), word(at + 8 + kind * 4), kind == 1 ? 8 : 16);
    }
    for (const uint32_t list : {24, 32}) {
        inside(word(list + 4), word(list), 16);
        for (uint32_t i = 0; i < word(list); ++i) {
            const uint32_t at = word(list + 4) + i * 16;
            name(word(at));
            inside(word(at + 8), word(at + 4), 4), inside(word(at + 12), word(at + 4), 4);
        }
    }
}

}  // namespace

Bytes read_row(const fs::path& file, std::span<const uint8_t> table, size_t row, std::span<const RowField> fields, std::optional<uint32_t> source) {
    std::istringstream stream = open_mod_file(file);
    if (lower(utf8(file.extension())) != ".json") {
        Bytes bytes{std::istreambuf_iterator<char>(stream), {}};
        if (bytes.size() != row) throw std::runtime_error("it must have " + std::to_string(row) + " bytes");
        return bytes;
    }
    const json root = json::parse(stream);
    if (root.at("schema_version") != 1) throw std::runtime_error("schema_version must be 1");
    if (root.contains("source_id")) source = root["source_id"].get<uint32_t>();
    const size_t rows = table.size() / row;
    if (source && *source >= rows) throw std::runtime_error("source_id must be 0 through " + std::to_string(rows - 1));
    if (!source && !root.contains("bytes")) throw std::runtime_error("it needs source_id, the row that the rest comes from");
    Bytes result(row);
    if (source) std::ranges::copy(table.subspan(*source * row, row), result.begin());
    const auto write = [&](const json& bytes, size_t at) {
        if (at > row || bytes.size() > row - at) throw std::runtime_error("the bytes do not fit");
        for (const json& byte : bytes) {
            if (!byte.is_number_unsigned() || byte.get<uint64_t>() > 255) throw std::runtime_error("bytes must be 0 through 255");
            result[at++] = byte.get<uint8_t>();
        }
    };
    if (root.contains("bytes")) {
        if (root["bytes"].size() != row) throw std::runtime_error("bytes must have " + std::to_string(row) + " numbers");
        write(root["bytes"], 0);
    }
    if (root.contains("fields"))
        for (const auto& [name, value] : root["fields"].items()) {
            const auto field = std::ranges::find(fields, name, &RowField::name);
            if (field == fields.end()) throw std::runtime_error("unknown field " + name);
            uint32_t bits = 0, size = 4;
            if (field->type == RowField::kFloat) bits = std::bit_cast<uint32_t>(value.get<float>());
            else {
                size = field->type % 3 == 0 ? 1 : field->type % 3 == 1 ? 2 : 4;
                const bool has_sign = field->type >= RowField::kS8;
                const int64_t most = (int64_t(1) << (size * 8 - has_sign)) - 1, least = has_sign ? -most - 1 : 0;
                const bool fits = value.is_number_unsigned() ? value.get<uint64_t>() <= uint64_t(most) : value.is_number_integer() && value.get<int64_t>() >= least;
                if (!fits) throw std::runtime_error(name + " is not a number that fits");
                bits = uint32_t(value.get<int64_t>());
            }
            for (uint32_t i = 0; i < size; ++i) result[field->at + i] = uint8_t(bits >> (size - 1 - i) * 8);
        }
    if (root.contains("patches"))
        for (const json& patch : root["patches"]) write(patch.at("bytes"), patch.at("offset").get<uint32_t>());
    return result;
}

void change_resident_tables(PackedFile& tables, const std::vector<fs::path>& folders, std::vector<Diagnostic>& diagnostics) {
    if (tables.parts.size() != kTables.size()) throw std::runtime_error("operate_resident_param has other tables than expected");
    std::vector<Bytes> original;
    for (const auto& part : tables.parts) original.push_back(part.data);
    std::set<fs::path> seen;
    std::set<std::pair<size_t, uint32_t>> taken;
    for (const fs::path& mod : folders) {
        const fs::path folder = mod / "Resident";
        if (!is_folder(folder) || is_link(folder) || !seen.insert(folder).second) continue;
        std::error_code error;
        std::vector<fs::path> files;
        for (auto entry = fs::recursive_directory_iterator(folder, error); !error && entry != fs::recursive_directory_iterator(); entry.increment(error))
            if (is_own_file(entry->path(), mod)) files.push_back(entry->path());
        std::ranges::sort(files);
        for (const fs::path& file : files) try {
                const bool whole = file.parent_path() == folder;
                const std::string name = lower(utf8(whole ? file.stem() : file.parent_path().filename())), kind = lower(utf8(file.extension()));
                const auto table = std::ranges::find(kTables, name, [](const Table& one) { return std::string(one.name); });
                if (table == kTables.end() || (!whole && file.parent_path().parent_path() != folder)) throw std::runtime_error("the game has no table of this name that mods can change here");
                if (kind != ".json" && kind != ".bin") throw std::runtime_error("it must be .json or .bin");
                const auto number = size_t(table - kTables.begin());
                if (whole != !table->rows) throw std::runtime_error(whole ? "only single rows of this table can be changed" : "this table can only be replaced as a whole");
                uint32_t row = 0;
                if (!whole) {
                    const std::string digits = utf8(file.stem());
                    const auto [end, wrong] = std::from_chars(digits.data(), digits.data() + digits.size(), row);
                    if (wrong != std::errc{} || end != digits.data() + digits.size()) throw std::runtime_error("its name must be the number of a row");
                    if (row >= table->limit || (row >= table->rows && !table->grows) || (number == kPartAnimation && (row == 188 || row == 189))) throw std::runtime_error("the game cannot use a row of this number");
                }
                if (taken.contains({number, row})) throw std::runtime_error("another file has this already");
                const bool animation = number >= kTransformIn && number <= kTransformOut;
                const size_t size = !whole ? table->row : animation && kind == ".bin" ? size_t(ModFile(file).size()) : original[number].size();
                const Bytes bytes = read_row(file, original[number], size, fields_of(number), whole || row < table->rows ? std::optional(row) : std::nullopt);
                if (animation) check_animation(bytes);
                if (number == kCommonBlast) check_common_blast(bytes);
                Bytes& data = tables.parts[number].data;
                if (whole) data = bytes;
                else {
                    data.resize(std::max(data.size(), size_t(row + 1) * table->row));
                    std::ranges::copy(bytes, data.begin() + ptrdiff_t(row * table->row));
                }
                taken.insert({number, row});
            } catch (const std::exception& problem) {
                diagnostics.push_back({"resident_ignored", utf8(file.lexically_relative(mod)), problem.what(), file});
            }
    }
}

}  // namespace rb2::modloader
