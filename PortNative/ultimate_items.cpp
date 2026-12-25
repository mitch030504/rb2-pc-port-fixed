#include "ultimate_items.h"

#include <algorithm>
#include <charconv>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <tuple>
#include <utility>

#include "third_party/nlohmann/json.hpp"

#include "mod_file.h"
#include "paths.h"
#include "picture.h"

namespace rb2::modloader {
namespace {

namespace fs = std::filesystem;
using nlohmann::json;
using Error = std::runtime_error;

// Rows of the game's table that are the same placeholder or have no effect, and that its menu does not show.
constexpr uint32_t kFree[] = {364, 365, 366, 367, 368, 369, 370, 371, 372, 373, 374, 375, 376, 377, 138, 146, 147, 149, 152, 153, 155, 157, 158, 226};
constexpr uint32_t kGameCategories = 9, kSpecial = 4, kAbilityDown = 5;
constexpr int64_t kLeast = std::numeric_limits<int32_t>::min(), kMost = std::numeric_limits<int32_t>::max(), kAny = std::numeric_limits<uint32_t>::max();

void check_keys(const json& object, std::initializer_list<std::string_view> allowed) {
    if (!object.is_object()) throw Error("must be an object");
    for (const auto& [key, ignored] : object.items())
        if (std::ranges::find(allowed, key) == allowed.end()) throw Error("contains unknown field: " + key);
}
int64_t whole_value(const json& value, const std::string& name, int64_t least, int64_t most) {
    const bool whole = value.is_number_integer() && (!value.is_number_unsigned() || value.get<uint64_t>() <= uint64_t(most));
    if (!whole || value.get<int64_t>() < least || value.get<int64_t>() > most) throw Error(name + " must be a whole number from " + std::to_string(least) + " to " + std::to_string(most));
    return value.get<int64_t>();
}
int64_t whole(const json& object, const char* key, int64_t least, int64_t most, std::optional<int64_t> otherwise = {}) {
    if (!object.contains(key) && otherwise) return *otherwise;
    return whole_value(object.contains(key) ? object[key] : json(), key, least, most);
}
bool yes(const json& object, const char* key, bool otherwise) {
    if (!object.contains(key)) return otherwise;
    if (!object[key].is_boolean()) throw Error(std::string(key) + " must be true or false");
    return object[key].get<bool>();
}
std::string text(const json& object, const char* key) {
    if (!object.contains(key) || !object[key].is_string() || object[key].get_ref<const std::string&>().empty()) throw Error(std::string(key) + " must be a text");
    return object[key].get<std::string>();
}
std::vector<std::string> texts(const json& object, const char* key) {
    std::vector<std::string> list;
    if (!object.contains(key)) return list;
    if (!object[key].is_array()) throw Error(std::string(key) + " must be a list");
    for (const json& value : object[key]) {
        if (!value.is_string()) throw Error(std::string(key) + " must be a list of texts");
        list.push_back(value.get<std::string>());
    }
    return list;
}
template <typename Number, size_t kCount>
std::array<Number, kCount> numbers(const json& object, const char* key, int64_t least, int64_t most) {
    if (!object.contains(key) || !object[key].is_array() || object[key].size() != kCount) throw Error(std::string(key) + " must be a list of " + std::to_string(kCount) + " numbers");
    std::array<Number, kCount> list;
    for (size_t i = 0; i < kCount; ++i) list[i] = Number(whole_value(object[key][i], key, least, most));
    return list;
}

std::string read_text(const fs::path& path) {
    ModFile file(path);
    constexpr uint64_t kLargest = 1 << 20;
    std::string data(file && file.size() <= kLargest ? file.size() : 0, 0);
    if (data.empty() || !file.read(data.data(), data.size(), 0)) throw Error("cannot be read, or is empty or too large");
    if (data.starts_with("\xEF\xBB\xBF")) data.erase(0, 3);
    return data;
}

// The text in the file beside the settings, which is named there or has the usual name.
std::string text_of(const json& object, const char* key, const char* usual, const fs::path& folder, bool needed) {
    const std::string name = object.contains(key) ? text(object, key) : usual;
    const fs::path file = folder / from_utf8(name);
    if (!is_own_file(file, folder)) {
        if (needed) throw Error("missing text: " + name);
        return {};
    }
    std::string words = read_text(file);
    std::erase(words, '\r');
    words.erase(words.find_last_not_of(" \t\n") + 1);
    if (words.empty()) throw Error("text is empty: " + name);
    if (words.size() > 4096) throw Error("text exceeds 4096 bytes: " + name);
    static_cast<void>(json(words).dump());  // throws if it is not UTF-8
    return words;
}

void read_effect(const json& effect, UltimateItem& item) {
    const auto add = [](int32_t& sum, int64_t more) { sum = int32_t(std::clamp(sum + more, kLeast, kMost)); };
    const std::string type = effect.is_object() ? text(effect, "type") : "";
    if (type == "attribute_boost") {
        check_keys(effect, {"type", "melee", "power", "defense"});
        const auto melee = int32_t(whole(effect, "melee", -999, 999)), power = int32_t(whole(effect, "power", -999, 999)), defense = int32_t(whole(effect, "defense", -999, 999));
        if (!melee && !power && !defense) throw Error("attribute_boost cannot be entirely zero");
        if (defense < 0) throw Error("attribute_boost has a negative defense, which the game has no effect for");
        if (melee) item.effects.push_back({0, 0, {}, {{0, melee}, {1, melee}, {2, melee}, {3, melee}, {4, melee}}});
        if (power) item.effects.push_back({0, 0, {}, {{5, power}, {6, power}, {7, power}, {8, power}}});
        if (defense) item.effects.push_back({0, defense <= 50 ? 27u : 28u, defense <= 25 ? 14u : 15u, {}, {}});  // the effects of the game's own defense items
        add(item.scores[0], melee), add(item.scores[1], power), add(item.scores[2], defense);
    } else if (type == "raw_battle_aggregate") {
        check_keys(effect, {"type", "score_components", "masks"});
        const auto scores = numbers<int32_t, 4>(effect, "score_components", kLeast, kMost);
        const auto masks = numbers<uint32_t, 12>(effect, "masks", 0, kAny);
        for (size_t i = 0; i < 4; ++i) add(item.scores[i], scores[i]);
        for (size_t i = 0; i < 12; ++i) item.masks[i] |= masks[i];
    } else if (type == "raw_status_operation") {
        check_keys(effect, {"type", "operation", "group", "condition", "stats", "masks"});
        constexpr int64_t kNone = 0xFFFF;
        const int64_t condition = whole(effect, "condition", 0, kNone);
        if (condition > 63 && condition != kNone) throw Error("condition must be 0..63 or 65535");
        StatusEffect status{uint32_t(whole(effect, "operation", 0, 2)), uint32_t(whole(effect, "group", 0, 39)), {}, {}, numbers<uint32_t, 12>(effect, "masks", 0, kAny)};
        if (condition != kNone) status.condition = uint32_t(condition);
        if (!effect.contains("stats") || !effect["stats"].is_array() || effect["stats"].size() > 5) throw Error("stats must be a list of at most 5");
        for (const json& stat : effect["stats"]) {
            check_keys(stat, {"index", "amount"});
            const int64_t index = whole(stat, "index", -1, 56), amount = whole(stat, "amount", -32768, 32767);
            if (index >= 0) status.changes.push_back({uint32_t(index), int32_t(amount)});
        }
        item.effects.push_back(std::move(status));
    } else {
        throw Error((type.empty() ? "an effect" : type) + " is not an effect that works");  // nor do aura_override and replace_bound_skill in the original
    }
}

struct Found {  // an item, before it has a row
    UltimateItem item;
    std::vector<std::string> conflicts, groups;
    std::string category;
    UltimateList list;  // without a key if it is one of the game's
    int64_t category_order, order;
};
struct Limits {
    uint32_t character;
    std::optional<uint32_t> points;
    std::vector<std::string> categories, allowed, blocked;
};
struct Package {
    struct Category {
        uint32_t game = kSpecial;
        int64_t order = 0;
        bool visible = true, added = false;
        std::string name, description;
        bool in_etc = false;
    };
    std::map<std::string, Category> categories;
    std::vector<Found> items;
    std::vector<Limits> limits;
    std::vector<UltimateText> texts;
};

Package read_package(const fs::path& root) {
    Package package;
    // Calls `read` with the settings in every folder of `name`.
    const auto each = [&](const char* name, const char* settings, auto&& read) {
        std::vector<fs::path> folders;
        std::error_code error;
        for (const auto& entry : fs::directory_iterator(root / name, error))
            if (is_own_file(entry.path() / settings, root)) folders.push_back(entry.path());
        std::ranges::sort(folders);
        for (const fs::path& folder : folders) try {
                const json object = json::parse(read_text(folder / settings));
                if (!object.is_object() || whole(object, "schema_version", 1, 1) != 1) throw Error("must be an object");
                read(object, folder);
            } catch (const std::exception& e) {
                throw Error(std::string(name) + "/" + utf8(folder.filename()) + ": " + e.what());
            }
    };
    each("Categories", "category.json", [&](const json& object, const fs::path& folder) {
        check_keys(object, {"schema_version", "id", "key", "order", "menu", "visible", "name", "description", "icon"});
        const uint32_t id = uint32_t(whole(object, "id", 0, kAny));
        if (object.contains("menu") && object["menu"] != "top_level" && object["menu"] != "etc") throw Error("category menu must be top_level or etc");
        const bool added = id >= kGameCategories, in_etc = object.contains("menu") && object["menu"] == "etc";
        // The items of an added one share one of the game's lists, which the menu fills for the category that is chosen.
        const uint32_t game = !added ? id : in_etc ? kAbilityDown : kSpecial;
        Package::Category category{game, whole(object, "order", kLeast, kMost, 0), yes(object, "visible", true), added, text_of(object, "name", "Name_US.txt", folder, true), text_of(object, "description", "Description_US.txt", folder, false), in_etc};
        if (!package.categories.emplace(text(object, "key"), std::move(category)).second) throw Error("its key is used twice");
    });
    each("Items", "item.json", [&](const json& object, const fs::path& folder) {
        check_keys(object, {"schema_version", "key", "id", "real_item_id", "retail_internal_index", "category", "order", "cost", "show_cost", "display_values", "visible", "acquired", "selectable", "activate_hidden", "name",
                            "description", "icon", "exclusive_groups", "conflicts_with", "effects"});
        Found found;
        UltimateItem& item = found.item;
        const uint32_t id = uint32_t(whole(object, "id", 0, kAny));
        item.of_game = yes(object, "activate_hidden", false);
        if (item.of_game != id < UltimateItem::kGameItems) throw Error(item.of_game ? "activate_hidden is only for items 0..377 of the game" : "an item needs an id from 384");
        if (!item.of_game && id < 384) throw Error("item IDs 378..383 are reserved");
        item.key = text(object, "key");
        const size_t colon = item.key.find(':');
        if (!item.of_game && (colon == 0 || colon == item.key.npos || item.key.find_first_of("\r\n") != item.key.npos)) throw Error("key must be like my_mod:item");
        if (item.of_game) item.slot = id;
        found.category = text(object, "category");
        const auto category = package.categories.find(found.category);
        if (category != package.categories.end()) item.category = category->second.game;
        else throw Error("references missing category " + found.category);
        found.category_order = category->second.order;
        if (category->second.added) found.list = {found.category, category->second.name, category->second.description, category->second.in_etc};
        found.order = whole(object, "order", kLeast, kMost, 0);
        item.cost = int32_t(whole(object, "cost", kLeast, kMost));
        item.show_cost = yes(object, "show_cost", item.cost != 0);
        item.acquired = yes(object, "acquired", true), item.selectable = yes(object, "selectable", true);
        found.conflicts = texts(object, "conflicts_with"), found.groups = texts(object, "exclusive_groups");
        item.name = text_of(object, "name", "Name_US.txt", folder, !item.of_game), item.description = text_of(object, "description", "Description_US.txt", folder, !item.of_game);
        if (!object.contains("effects") || !object["effects"].is_array() || (object["effects"].empty() && !item.of_game)) throw Error("effects must be a list with at least one");
        if (!item.of_game)
            for (const json& effect : object["effects"]) read_effect(effect, item);
        if (object.contains("display_values")) item.scores = numbers<int32_t, 4>(object, "display_values", kLeast, kMost);
        if (yes(object, "visible", true) && category->second.visible) package.items.push_back(std::move(found));
    });
    each("Characters", "rules.json", [&](const json& object, const fs::path&) {
        check_keys(object, {"schema_version", "identity", "base_point_limit", "allowed_categories", "allowed_items", "blocked_items"});
        const std::string identity = text(object, "identity");
        uint32_t character = 100;
        if (identity.starts_with("retail:")) std::from_chars(identity.data() + 7, identity.data() + identity.size(), character);
        if (character >= 100) throw Error("identity must be like retail:004");
        Limits limits{character, {}, texts(object, "allowed_categories"), texts(object, "allowed_items"), texts(object, "blocked_items")};
        if (object.contains("base_point_limit")) limits.points = uint32_t(whole(object, "base_point_limit", 0, kMost));
        package.limits.push_back(std::move(limits));
    });
    std::error_code error;
    for (const auto& entry : fs::directory_iterator(root / "RetailText", error)) {
        if (!is_folder(entry.path()) || is_link(entry.path())) continue;
        const std::string name = utf8(entry.path().filename());
        uint32_t slot = UltimateItem::kGameItems;
        const auto [end, wrong] = std::from_chars(name.data(), name.data() + name.size(), slot);
        if (wrong != std::errc{} || end != name.data() + name.size() || slot >= UltimateItem::kGameItems) throw Error("RetailText/" + name + ": must be the number of an item from 0 to 377");
        package.texts.push_back({slot, text_of(json::object(), "name", "Name_US.txt", entry.path(), false), text_of(json::object(), "description", "Description_US.txt", entry.path(), false)});
    }
    return package;
}

// An item keeps its row for as long as the file has it; the rows of items that are gone are taken only when there is no other.
void give_slots(std::vector<Found>& items, const fs::path& file, std::vector<Diagnostic>& diagnostics) {
    std::map<uint32_t, std::string> taken;
    std::ifstream in(file);
    for (std::string line; std::getline(in, line);) {
        std::istringstream words(line);
        uint32_t slot;
        std::string key;
        if (words >> slot && std::getline(words >> std::ws, key) && std::ranges::contains(kFree, slot)) taken[slot] = key;
    }
    const auto before = taken;
    std::set<std::string> keys;
    std::vector<uint32_t> free(std::begin(kFree), std::end(kFree));
    for (const Found& found : items) {
        keys.insert(found.item.key);
        if (found.item.of_game) std::erase(free, found.item.slot);
    }
    std::erase_if(items, [&](Found& found) {
        if (found.item.of_game) return false;
        auto slot = std::ranges::find_if(free, [&](uint32_t row) { return taken.contains(row) && taken[row] == found.item.key; });
        if (slot == free.end()) slot = std::ranges::find_if(free, [&](uint32_t row) { return !taken.contains(row); });
        if (slot == free.end()) slot = std::ranges::find_if(free, [&](uint32_t row) { return !keys.contains(taken[row]); });
        if (slot == free.end()) {
            diagnostics.push_back({"item_ignored", found.item.key, "the game has room for " + std::to_string(free.size()) + " added items", file});
            return true;
        }
        taken[found.item.slot = *slot] = found.item.key;
        return false;
    });
    if (taken == before) return;
    std::error_code error;
    fs::create_directories(file.parent_path(), error);
    const fs::path fresh = fs::path(file) += ".new";
    std::ofstream out(fresh);
    for (const auto& [slot, key] : taken) out << slot << ' ' << key << '\n';
    out.close();
    if (out) fs::rename(fresh, file, error);
    if (!out || error) diagnostics.push_back({"items_not_saved", "UltimateCustomize", "cannot write the list of rows", file});
}

// Presentation/Original/<part of the menu>/<name of the game's texture>.png or .jpg
void find_pictures(const fs::path& root, std::map<std::string, fs::path>& pictures) {
    std::error_code error;
    for (const char* const part : {"custom_item_list_2", "custom_power_plate", "custom_skill_l"})
        for (const auto& entry : fs::directory_iterator(root / "Presentation" / "Original" / part, error))
            if (is_picture(entry.path()) && is_own_file(entry.path(), root)) pictures.emplace(std::string(part) + "/" + lower(utf8(entry.path().stem())), entry.path());
}

}  // namespace

UltimateItems find_ultimate_items(const fs::path& modloader, const fs::path& slots, std::vector<Diagnostic>& diagnostics) {
    std::vector<Found> found;
    std::vector<Limits> limits;
    UltimateItems result;
    std::set<std::string> keys;
    std::set<uint32_t> of_game;
    for (const fs::path& root : folders_of(modloader, "UltimateCustomize")) {
        if (!is_folder(root) || is_link(root)) continue;
        find_pictures(root, result.pictures);
        try {
            Package package = read_package(root);
            std::set<std::string> own;
            std::set<uint32_t> own_of_game;
            for (const Found& item : package.items)
                if (keys.contains(item.item.key) || !own.insert(item.item.key).second || (item.item.of_game && (of_game.contains(item.item.slot) || !own_of_game.insert(item.item.slot).second))) throw Error(item.item.key + " is there twice");
            keys.merge(own), of_game.merge(own_of_game);
            found.insert(found.end(), std::make_move_iterator(package.items.begin()), std::make_move_iterator(package.items.end()));
            limits.insert(limits.end(), std::make_move_iterator(package.limits.begin()), std::make_move_iterator(package.limits.end()));
            result.texts.insert(result.texts.end(), std::make_move_iterator(package.texts.begin()), std::make_move_iterator(package.texts.end()));
        } catch (const std::exception& e) {  // all or nothing, as in the original
            diagnostics.push_back({"items_ignored", root == modloader / "UltimateCustomize" ? "UltimateCustomize" : utf8(root.parent_path().filename()), e.what(), root});
        }
    }
    std::ranges::stable_sort(found, {}, [](const Found& item) { return std::tuple(item.item.category, item.category_order, item.order, item.item.key); });
    if (!found.empty()) give_slots(found, slots, diagnostics);

    const auto slot_of = [&](const std::string& key) -> std::optional<uint32_t> {
        const auto item = std::ranges::find(found, key, [](const Found& other) -> const std::string& { return other.item.key; });
        if (item != found.end()) return item->item.slot;
        uint32_t slot = UltimateItem::kGameItems;
        if (key.starts_with("retail:")) std::from_chars(key.data() + 7, key.data() + key.size(), slot);
        return slot < UltimateItem::kGameItems ? std::optional(slot) : std::nullopt;
    };
    for (Found& item : found) {
        for (const std::string& key : item.conflicts)
            if (const auto slot = slot_of(key)) item.item.conflicts.push_back(*slot);
        for (const Found& other : found)
            if (&other != &item && std::ranges::find_first_of(item.groups, other.groups) != item.groups.end()) item.item.conflicts.push_back(other.item.slot);
        if (!item.list.key.empty()) {
            const auto list = std::ranges::find(result.lists, item.list.key, &UltimateList::key);
            item.item.list = uint32_t(list - result.lists.begin());
            if (list == result.lists.end()) result.lists.push_back(item.list);
        }
        result.items.push_back(item.item);
    }
    for (const Limits& limit : limits) {
        UltimateRules rules{limit.character, limit.points, {}};
        for (const std::string& key : limit.blocked)
            if (const auto slot = slot_of(key)) rules.blocked.push_back(*slot);
        if (!limit.allowed.empty() || !limit.categories.empty())
            for (const Found& item : found)
                if (!std::ranges::contains(limit.allowed, item.item.key) && !std::ranges::contains(limit.categories, item.category)) rules.blocked.push_back(item.item.slot);
        result.rules.push_back(std::move(rules));
    }
    return result;
}

}  // namespace rb2::modloader
