#include "ultimate_items.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <rex/kernel/heap.h>
#include <rex/kernel/thread_state.h>
#include <rex/logging/log_category.h>

#include "../../PortNative/paths.h"
#include "../../PortNative/picture.h"
#include "mods.h"
#include "world_draw.h"

namespace {

using rb2::modloader::StatusEffect;
using rb2::modloader::UltimateList;
using rb2::modloader::UltimateItem;

constexpr uint32_t kItems = UltimateItem::kGameItems, kRow = 0x54, kNone = 0xFFFFFFFF;

const std::vector<UltimateItem>& items() { return GetUltimateItems().items; }

// The rows with name, description, cost, scores and effects are always in memory.
void fill_rows(const Memory& memory, uint32_t resident) {
    const uint32_t file = resident ? memory.get(resident + 0x68) : 0, data = file ? memory.get(memory.get(file + 0x44) + 0x70) + memory.get(file + 0x30) : 0;
    if (!data) return;
    const uint32_t rows = memory.get(data + 0x1F0) + data;
    constexpr uint32_t kShown = 2;  // the game only asks for 1, which hides an item. This also tells whether the rows are filled.
    if (items().empty() || memory.get(rows + items().front().slot * kRow + 32) == kShown) return;
    for (const UltimateItem& item : items()) {
        const uint32_t row = rows + item.slot * kRow;
        memory.set(row + 8, uint32_t(item.cost));
        memory.set(row + 32, kShown);
        if (item.of_game) continue;
        memory.set(row + 12, item.category);
        for (uint32_t i = 0; i < 4; ++i) memory.set(row + 16 + i * 4, uint32_t(item.scores[i]));
        for (uint32_t i = 0; i < 12; ++i) memory.set(row + 36 + i * 4, item.masks[i]);
    }
    REXLOG_INFO("mods: {} items for Ultimate Customize", items().size());
}

void FindResident(PPCContext& __restrict ctx, uint8_t* base);
Hook find_resident{0x82178E70, FindResident};
void FindResident(PPCContext& __restrict ctx, uint8_t* base) {
    find_resident.game(ctx, base);
    fill_rows({base}, ctx.r3.u32);
}

void take_places(const Memory& memory, uint32_t order);

// The menu's own tables, which it reads again each time it opens.
void fill_menu(PPCContext& ctx, uint8_t* base) {
    constexpr uint32_t kCategories = 9, kLongestList = 50, kLongestName = 40, kLongestText = 200, kConflicts = 128;
    const Memory memory{base};
    const uint32_t menu = ctx.r4.u32, texts = ctx.r6.u32 + memory.get(ctx.r6.u32 + 0x40);
    const uint32_t order = menu + memory.get(menu + 0x580), characters = menu + memory.get(menu + 0x4F0), conflicts = menu + memory.get(menu + 0x520), points = menu + memory.get(menu + 0x550);
    const uint32_t resident = call(find_resident, ctx, base, {});
    fill_rows(memory, resident);
    const uint32_t file = memory.get(resident + 0x68), data = memory.get(memory.get(file + 0x44) + 0x70) + memory.get(file + 0x30), rows = memory.get(data + 0x1F0) + data;

    std::array<uint32_t, kCategories> length{};
    for (const UltimateItem& item : items()) memory.set(order + item.slot * 12 + 4, kNone);  // the menu opens more than once with the same tables
    for (uint32_t i = 0; i < kItems; ++i)
        if (const uint32_t category = memory.get(order + i * 12 + 4); category < kCategories) length[category] = std::max(length[category], memory.get(order + i * 12 + 8) + 1);

    constexpr uint32_t kName = text_size(kLongestName), kSize = kName + text_size(kLongestText);
    static const uint32_t room = items().empty() ? 0 : rex::kernel::ThreadState::Get()->GetAddressSpace()->SystemHeapAlloc(uint32_t(items().size()) * kSize, 16);
    const auto& other = GetUltimateItems().texts;
    static const uint32_t other_room = other.empty() ? 0 : rex::kernel::ThreadState::Get()->GetAddressSpace()->SystemHeapAlloc(uint32_t(other.size()) * kSize, 16);
    for (size_t i = 0; other_room && texts % 16 == 0 && i < other.size(); ++i) {
        const uint32_t row = rows + other[i].slot * kRow, at = other_room + uint32_t(i) * kSize;
        if (!other[i].name.empty()) memory.set(row, own_text(base, texts, at, other[i].name, kLongestName));
        if (!other[i].description.empty()) memory.set(row + 4, own_text(base, texts, at + kName, other[i].description, kLongestText));
    }
    const uint32_t save = memory.get(memory.get(0x8264C2B8));
    for (size_t i = 0; i < items().size(); ++i) {
        const UltimateItem& item = items()[i];
        const uint32_t row = rows + item.slot * kRow, at = room + uint32_t(i) * kSize;
        if (length[item.category] >= kLongestList) {
            REXLOG_WARN("mods: no room for {} in its list", item.key);
            continue;
        }
        memory.set(order + item.slot * 12 + 4, item.category);
        memory.set(order + item.slot * 12 + 8, length[item.category]++);
        if (room && texts % 16 == 0) {
            if (!item.name.empty()) memory.set(row, own_text(base, texts, at, item.name, kLongestName));
            if (!item.description.empty()) memory.set(row + 4, own_text(base, texts, at + kName, item.description, kLongestText));
        }
        if (!item.of_game || !item.selectable)
            for (uint32_t word = 0; word < 4; ++word) memory.set(characters + item.slot * 20 + 4 + word * 4, item.selectable ? kNone : 0);
        if (const uint32_t bits = save + 0x20 + (0x16A8 + item.slot / 32) * 4; item.acquired) memory.set(bits, memory.get(bits) | 1u << item.slot % 32);
    }
    const auto exclude = [&](uint32_t one, uint32_t other) {
        for (uint32_t i = 0; i < kItems; ++i) {
            const uint32_t list = conflicts + i * (4 + kConflicts * 4);
            if (memory.get(list) != one) continue;
            for (uint32_t cell = list + 4; cell < list + 4 + kConflicts * 4; cell += 4) {
                if (memory.get(cell) == other) return;
                if (memory.get(cell) == kNone) return memory.set(cell, other);
            }
        }
    };
    for (const UltimateItem& item : items())
        for (const uint32_t other : item.conflicts) exclude(item.slot, other), exclude(other, item.slot);
    for (const auto& rules : GetUltimateItems().rules) {
        if (rules.points) memory.set(points + rules.character * 8 + 4, *rules.points);
        for (const uint32_t slot : rules.blocked) {
            const uint32_t word = characters + slot * 20 + 4 + rules.character / 32 * 4;
            memory.set(word, memory.get(word) & ~(1u << rules.character % 32));
        }
    }
    take_places(memory, order);
}

// The categories of mods. In the menu they follow the game's six rows, or its four under "Etc.". The items of the one below the cursor take the place of
// those of a list of the game, which that builds again then, so all that happens in a list is the game's own work.
constexpr uint32_t kListSprites = 0x130, kHelp = 204, kView = 180, kItemView = 3, kLastItemView = 11, kRowsShown = 6;
struct Page {  // one of the two menus of categories
    uint32_t state, model, rows, stand_in, list;  // the row, and its list, that stand in for a category of a mod
    std::vector<uint32_t> added{};  // of `UltimateItems::lists`
    uint32_t first = 0, lit = 0;  // the row that is shown at the top, and the place of the one with the light
    uint32_t count() const { return rows + uint32_t(added.size()); }
};
Page pages[] = {{8, 0xA210, 6, 4, 4}, {9, 0xA214, 4, 0, 5}};
struct Places {  // of the items in the game's lists, as they are when the menu opens
    uint32_t category, place;
};
std::array<Places, kItems> places;
uint32_t names = 0;  // of the added categories, with their descriptions
std::optional<uint32_t> in_list;  // the added category that the game's list has now
constexpr uint32_t kLongestList = 40, kLongestHelp = 200, kListName = 2 * (kLongestList + 2), kListText = kListName + 2 * (kLongestHelp + 2);

Page* page_of(uint32_t view) { return view == 1 || view == 2 ? &pages[view - 1] : nullptr; }
uint32_t cursor_of(const Memory& memory, uint32_t menu, const Page& page) { return memory.get(memory.get(memory.get(menu + page.model) + 4) + 32) + 28; }

Hook build_lists{0x82307638, nullptr};

void take_places(const Memory& memory, uint32_t order) {
    for (uint32_t i = 0; i < kItems; ++i) places[i] = {memory.get(order + i * 12 + 4), memory.get(order + i * 12 + 8)};
    in_list.reset();
    for (Page& page : pages) page.added.clear(), page.first = 0;
    const auto& lists = GetUltimateItems().lists;
    if (lists.empty()) return;
    if (!names) names = rex::kernel::ThreadState::Get()->GetAddressSpace()->SystemHeapAlloc(uint32_t(lists.size()) * kListText, 16);
    if (!names) return;
    for (uint32_t i = 0; i < lists.size(); ++i) {
        pages[lists[i].in_etc].added.push_back(i);
        write_text(memory.base, names + i * kListText, lists[i].name, kLongestList), write_text(memory.base, names + i * kListText + kListName, lists[i].description, kLongestHelp);
    }
    in_list = uint32_t(lists.size());  // of none, so that the first look at the menu takes them out of the game's lists
}

void fill_list(const PPCContext& ctx, uint8_t* base, uint32_t menu, std::optional<uint32_t> list) {
    if (list == in_list) return;
    in_list = list;
    const Memory memory{base};
    const uint32_t order = memory.get(menu + 0xA578);
    const uint32_t taken = list ? pages[GetUltimateItems().lists[*list].in_etc].list : kNone;
    for (uint32_t i = 0; i < kItems; ++i) memory.set(order + i * 12 + 4, places[i].category == taken ? kNone : places[i].category), memory.set(order + i * 12 + 8, places[i].place);
    uint32_t place = 0;
    for (const UltimateItem& item : items())
        if (item.list) memory.set(order + item.slot * 12 + 4, item.list == list && places[item.slot].category != kNone ? taken : kNone), memory.set(order + item.slot * 12 + 8, item.list == list ? place++ : 0);
    call(build_lists, ctx, base, {menu});
}

// The input of the menus.
void ChooseItems(PPCContext& __restrict ctx, uint8_t* base);
Hook choose_items{0x823004F0, ChooseItems};  // (the owner of the menu)
void ChooseItems(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t owner = ctx.r3.u32, state = memory.get(owner + 60), menu = memory.get(owner + 76);
    const auto page = std::ranges::find(pages, state, &Page::state);
    if (page == std::end(pages) || page->added.empty() || !menu) return choose_items.game(ctx, base);
    const uint32_t cursor = cursor_of(memory, menu, *page), row = memory.get(cursor);
    if (row < page->rows) return choose_items.game(ctx, base);
    memory.set(cursor, page->stand_in);
    choose_items.game(ctx, base);
    const uint32_t now = memory.get(cursor), all = page->count();
    if (now == page->stand_in) memory.set(cursor, row);
    else memory.set(cursor, now == page->stand_in + 1 ? (row + 1) % all : row - 1);
}

// The light behind the chosen row. The game moves it with the input, where the cursor is not the place in the window yet.
bool drawing = false;
template <Hook* kHook>
void LightRow(PPCContext& __restrict ctx, uint8_t* base) {  // (the menu)
    const Page* const page = page_of(Memory{base}.get(ctx.r3.u32 + kView));
    if (drawing || !page || page->added.empty()) kHook->game(ctx, base);
}
extern Hook light_on, light_off;
Hook light_on{0x82309A40, LightRow<&light_on>}, light_off{0x82309B58, LightRow<&light_off>};

// The menus as they are drawn: a window of six rows, and the game knows no others.
void ShowMenu(PPCContext& __restrict ctx, uint8_t* base);
Hook show_menu{0x82303A80, ShowMenu};  // (the menu)
void ShowMenu(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t menu = ctx.r3.u32, view = memory.get(menu + kView);
    if (GetUltimateItems().lists.empty()) return show_menu.game(ctx, base);
    if (view < kItemView && !page_of(view)) fill_list(ctx, base, menu, std::nullopt);
    Page* const page = page_of(view);
    if (!page || page->added.empty()) return show_menu.game(ctx, base);

    const uint32_t model = memory.get(memory.get(menu + page->model) + 4), last = page->count() - 1;
    memory.set(model + 8, last), memory.set(model + 24, last + 1), memory.set(memory.get(model + 32) + 8, last);
    const uint32_t cursor = cursor_of(memory, menu, *page), row = std::min(memory.get(cursor), last);
    page->first = std::clamp(page->first, row < kRowsShown ? 0 : row - kRowsShown + 1, row);
    fill_list(ctx, base, menu, row < page->rows ? std::nullopt : std::optional(page->added[row - page->rows]));
    drawing = true;
    const uint32_t shown = row - page->first;
    if (memory.get(menu + 92) || memory.get(menu + 100)) page->lit = shown;  // it opens, and the game puts the light there
    if (page->lit != shown) {
        memory.set(cursor, page->lit), call(light_off, ctx, base, {menu});
        memory.set(cursor, shown), call(light_on, ctx, base, {menu});
        page->lit = shown;
    }
    memory.set(cursor, shown);
    show_menu.game(ctx, base);
    memory.set(cursor, row);
    drawing = false;

    constexpr uint32_t kGrey = 0xFF646464;
    struct Row {
        uint32_t text;
        bool grey;
    } rows[kRowsShown];
    const auto sprite = [&](uint32_t i) { return memory.get(menu + kListSprites + i * 4); };
    for (uint32_t i = 0; i < kRowsShown; ++i) rows[i] = {memory.get(sprite(i) + 0x54), memory.get(sprite(i) + 8) == kGrey};
    for (uint32_t i = 0; i < kRowsShown && page->first + i <= last; ++i) {
        const uint32_t at = page->first + i, to = sprite(i);
        const bool own = at >= page->rows, grey = !own && rows[at].grey, chosen = at == row;
        memory.set(to + 0x54, own ? names + page->added[at - page->rows] * kListText : rows[at].text), memory.set(to + 0x58, 0);
        const uint32_t top = grey ? kGrey : chosen ? 0xFFEBEB64 : 0xFFF5F5F5, bottom = grey ? kGrey : chosen ? 0xFFE18732 : 0xFF828282;
        memory.set(to + 8, top), memory.set(to + 12, top), memory.set(to + 16, bottom), memory.set(to + 20, bottom);
        memory.set(to + 0x2C, chosen && !grey ? 0xFF501E00 : 0xFF000000);
    }
}

// The words at the bottom: what a category or an item is, and what the item costs.
void ShowHelp(PPCContext& __restrict ctx, uint8_t* base);
Hook show_help{0x8230A1B0, ShowHelp};  // (the menu)
void ShowHelp(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t menu = ctx.r3.u32, view = memory.get(menu + kView);
    Page* const page = page_of(view);
    if (page && !page->added.empty()) {
        const uint32_t cursor = cursor_of(memory, menu, *page), shown = memory.get(cursor), row = page->first + shown;
        memory.set(cursor, row < page->rows ? row : page->stand_in);
        show_help.game(ctx, base);
        memory.set(cursor, shown);
        const uint32_t help = memory.get(menu + kHelp);
        if (row < page->rows || memory.get(help + 116)) return;
        const uint32_t words = names + page->added[row - page->rows] * kListText + kListName, sprite = memory.get(help + 88);
        memory.set(help + 76, words), memory.set(help + 80, 0), memory.set(help + 84, 0), memory.set(sprite + 84, words), memory.set(sprite + 88, 0);
        return;
    }
    show_help.game(ctx, base);
    if (view && (view < kItemView || view > kLastItemView)) return;
    constexpr uint32_t kLists = 0xA20C, kLongest = 50, kRowSize = 44, kSlot = 8;
    const uint32_t model = memory.get(menu + kLists + view * 4), row = model ? memory.get(memory.get(memory.get(model + 4) + 32) + 28) : kNone;
    uint32_t slot = kNone;
    if (row < kLongest) slot = view ? memory.get(menu + 0x1FC + ((view - kItemView) * kLongest + row) * kRowSize + kSlot) : memory.get(menu + 0xA28C + row * 4);
    const auto item = std::ranges::find(items(), slot, &UltimateItem::slot);
    if (item == items().end() || item->show_cost) return;
    for (const uint32_t part : {0x168u, 0x17Cu, 0x190u}) {  // the word, its sign and the number
        const uint32_t sprite = memory.get(menu + part);
        if (sprite) memory.set(sprite + 0x54, 0), memory.set(sprite + 0x58, 0), memory.set(sprite + 0x5C, 0);
    }
}

template <Hook* kHook>
void OpenMenu(PPCContext& __restrict ctx, uint8_t* base) {
    if (const auto& all = GetUltimateItems(); !all.items.empty() || !all.rules.empty() || !all.texts.empty()) fill_menu(ctx, base);
    kHook->game(ctx, base);
}
extern Hook open_items, open_list;
Hook open_items{0x82303500, OpenMenu<&open_items>}, open_list{0x8230E470, OpenMenu<&open_list>};

// In a fight: the values of a fighter have its chosen items at +0x34 and the effects that are left of them at +0x2324.
template <typename Use>
void each_chosen(const Memory& memory, uint32_t values, Use&& use) {
    for (const UltimateItem& item : items())
        if (!item.of_game && memory.get(values + 0x34 + item.slot / 32 * 4) >> item.slot % 32 & 1)
            for (const StatusEffect& effect : item.effects) use(effect);
}

void CancelEffects(PPCContext& __restrict ctx, uint8_t* base);
Hook cancel_effects{0x821FBCD8, CancelEffects};  // (values of a fighter, of the opponent)
void CancelEffects(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t own = ctx.r3.u32, opponent = ctx.r4.u32;
    cancel_effects.game(ctx, base);
    if (!own || !opponent) return;
    const auto take_away = [&](const StatusEffect& effect) {
        for (uint32_t i = 0; i < effect.masks.size(); ++i) memory.set(own + 0x2324 + i * 4, memory.get(own + 0x2324 + i * 4) & ~effect.masks[i]);
    };
    each_chosen(memory, opponent, take_away);
    each_chosen(memory, own, [&](const StatusEffect& effect) {
        if (effect.operation == 1) take_away(effect);
    });
}

void ApplyEffects(PPCContext& __restrict ctx, uint8_t* base);
Hook apply_effects{0x821FBFA0, ApplyEffects};  // (values of a fighter)
void ApplyEffects(PPCContext& __restrict ctx, uint8_t* base) {
    constexpr uint32_t kPerItem = 26;  // with this condition an effect counts once for every chosen item
    const Memory memory{base};
    const uint32_t values = ctx.r3.u32;
    apply_effects.game(ctx, base);
    if (!values) return;
    each_chosen(memory, values, [&](const StatusEffect& effect) {
        const uint32_t times = effect.condition == kPerItem ? memory.get(values + 100) : 1;
        for (const auto& change : effect.changes) {
            const uint32_t at = values + (effect.group * 0x39 + change.value + 0x1A) * 4;
            memory.set(at, memory.get(at) + uint32_t(change.amount) * times);
        }
        if (effect.condition) base[values + 0x2354 + effect.group * 8 + *effect.condition / 8] |= uint8_t(1u << *effect.condition % 8);
    });
}

// Pictures of mods in the place of the textures that a part of the menu shows. Only there: other menus share some of them.
const char* building = nullptr;

// Its texture in the game's memory, which stays there. 0 without a picture.
uint32_t own_picture(uint8_t* base, uint32_t package, uint32_t number) {
    static std::map<std::string, uint32_t> known;
    const Memory memory{base};
    const uint32_t entry = memory.get(package + 208) + number * 32;
    std::string name = rb2::modloader::lower(reinterpret_cast<const char*>(base + memory.get(package + 204) + memory.get(entry + 8)));
    for (const char* const end : {".png", ".dds", ".tga"})
        if (name.ends_with(end)) name.resize(name.size() - 4);
    const auto& pictures = GetUltimateItems().pictures;
    const auto file = pictures.find(std::string(building) + "/" + name);
    if (file == pictures.end()) return 0;
    const auto [texture, fresh] = known.emplace(file->first, 0);
    if (!fresh) return texture->second;
    try {
        const auto [wide, high] = rb2::modloader::picture_size(file->second);
        const uint32_t width = std::clamp((wide + 31) / 32 * 32, 32u, 2048u), height = std::clamp(high, 1u, 2048u);  // a row of pixels takes a multiple of 128 bytes
        const auto picture = rb2::modloader::read_picture(file->second, width, height);
        const Texture made = new_texture(base, width, height, false);
        if (!made.at) throw std::runtime_error("no memory");
        std::ranges::copy(picture, base + made.pixels);
        REXLOG_INFO("mods: {} is a picture of the mod", file->first);
        return texture->second = made.at;
    } catch (const std::exception& error) {
        REXLOG_WARN("mods: {}: {}", file->first, error.what());
        return 0;
    }
}

constexpr uint32_t kTexture = 0x54583244;  // "TX2D"

// The parts of the menu, by the names that the original gives them.
constexpr const char* kParts[]{"custom_item_list_2", "custom_power_plate", "custom_skill_l"};
template <Hook* kHook, int kPart>
void Build(PPCContext& __restrict ctx, uint8_t* base) {
    const char* const before = std::exchange(building, kParts[kPart]);
    kHook->game(ctx, base);
    building = before;
}
extern Hook item_list, power_plate, skill_list;
Hook item_list{0x82313A18, Build<&item_list, 0>}, power_plate{0x8230E470, Build<&power_plate, 1>}, skill_list{0x82317340, Build<&skill_list, 2>};

// (package, number, kind)
extern Hook find_texture;
void FindTexture(PPCContext& __restrict ctx, uint8_t* base) {
    const uint32_t package = ctx.r3.u32;
    find_texture.game(ctx, base);
    if (!building || !ctx.r3.u32 || GetUltimateItems().pictures.empty()) return;
    const Memory memory{base};
    for (uint32_t i = 0; i < memory.get(package + 216); ++i)
        if (memory.get(memory.get(package + 220) + i * 4) == ctx.r3.u32 && memory.get(memory.get(package + 208) + i * 32) == kTexture) {
            if (const uint32_t own = own_picture(base, package, i)) ctx.r3.u64 = own;
            return;
        }
}
Hook find_texture{0x823BED78, FindTexture};

Hook* const all[] = {&item_list, &power_plate, &skill_list, &find_texture, &find_resident, &open_items, &open_list, &build_lists, &choose_items, &light_on, &light_off, &show_menu, &show_help, &cancel_effects, &apply_effects};

}  // namespace

std::span<Hook* const> UltimateItemHooks() { return all; }
