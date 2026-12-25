#include "character_select.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <map>
#include <ranges>
#include <string>
#include <vector>

#include <rex/logging/log_category.h>

#include <rex/kernel/heap.h>
#include <rex/kernel/thread_state.h>

#include "../../PortNative/paths.h"
#include "../../PortNative/png.h"
#include "character_list.h"
#include "hook.h"
#include "mods.h"
#include "pc_menu.h"
#include "select_fighters.h"
#include "world_draw.h"

namespace {

constexpr uint32_t kSelection = 0x8264C39C, kChips = 0x8264C3EC, kUnlocked = 0x8264C2B8, kPack = 0x3C;
constexpr uint32_t kShoulderLeft = 0x0100, kShoulderRight = 0x0200, kRandom = 0x00800000;
constexpr int kNobody = -1, kUnknown = -2;

// The game's grid of characters, one for each player. Both show the same table and pictures.
struct Grid {
    static constexpr uint32_t kShared = 48, kInput = 52, kPlayer = 56, kState = 60, kNext = 68, kLayout = 84, kOpen = 92, kColumn = 96, kRow = 100, kCharacter = 104, kResting = 116;
    static constexpr uint32_t kTable = 96, kPictures = 80;  // of what they share
    static constexpr int kRows = 4, kColumns = 18, kCells = kRows * kColumns;
};
Hook play_animation{0x8216EA58, nullptr}, get_picture{0x823BED78, nullptr}, back_sound{0x822AC488, nullptr}, show_cell{0x822AD018, nullptr}, team_size{0x822A5878, nullptr},
    same_fighter{0x822A6028, nullptr};

// The places for characters: all cells but the corners. With two people each has a half of them, once one of them turns a page.
constexpr int kPlaces = kGameItems, kHalf = kPlaces / 2;
constexpr auto kPlace = [] {
    std::array<int, kPlaces> cells{};
    int count = 0;
    for (int cell = 0; cell < Grid::kCells; ++cell)
        if (cell != 0 && cell != 17 && cell != 54 && cell != 71) cells[size_t(count++)] = cell;
    return cells;
}();
// Of the first 68 items, the game's own characters, as they are in each half.
constexpr auto kHalves = [] {
    std::array<std::array<int, kHalf>, 2> items{};
    std::array<size_t, 2> count{};
    for (int i = 0; i < kPlaces; ++i) {
        const size_t half = kPlace[size_t(i)] % Grid::kColumns >= Grid::kColumns / 2;
        items[half][count[half]++] = i;
    }
    return items;
}();

struct {
    bool changed = false;    // the grid shows something else than the game's own characters
    uint32_t shared = 0;     // what both grids have in common
    std::array<uint32_t, 2> grids{};
    std::array<uint8_t, Grid::kCells> table{}, shown{};  // the game's, and what is there now
    std::array<uint32_t, kPlaces> pictures{};
    std::array<int, Grid::kCells> items{};  // 0 to 67 the game's own characters, from 68 on the added ones, -1 nobody
    bool split = false;
    std::array<int, 2> page{}, item{kUnknown, kUnknown};
    std::array<bool, 2> here{}, fresh{}, picked{};  // is choosing in the grid, has to show its character again, has chosen from a page of added characters
} pages;
bool picking = false;

// What a player chooses at the moment, and what is in the team. Rows of 20 bytes.
uint32_t choice_row(const Memory& memory, uint32_t player) { return memory.get(kSelection) + 336 + player * 20; }
uint32_t member_row(const Memory& memory, uint32_t player, uint32_t member) { return memory.get(kSelection) + 16 + (player * 5 + member) * 20; }

int added_count() { return GetAddedCharacters() ? int(GetAddedCharacters()->forms().size()) : 0; }
int page_count() { return pages.split ? 2 + (added_count() + kHalf - 1) / kHalf : 1 + (added_count() + kPlaces - 1) / kPlaces; }
void set_page(uint32_t player, int page) { pages.split ? void(pages.page[player] = page) : pages.page.fill(page); }
int home(uint32_t player) { return pages.split ? int(player) : 0; }
// Those of Raging Blast 1 come first, as in the original port.
const std::vector<const rb2::modloader::AddedForm*>& added_items() {
    static const auto items = [] {
        std::vector<const rb2::modloader::AddedForm*> list;
        for (const bool first : {true, false})
            for (int i = 0; i < added_count(); ++i)
                if (const auto& form = GetAddedCharacters()->forms()[size_t(i)]; form.first_game == first) list.push_back(&form);
        return list;
    }();
    return items;
}
const rb2::modloader::AddedForm* added_at(int item) { return item >= kPlaces && item < kPlaces + added_count() ? added_items()[size_t(item - kPlaces)] : nullptr; }
int item_of(const rb2::modloader::AddedForm* form) { return kPlaces + int(std::ranges::find(added_items(), form) - added_items().begin()); }

// Calls use(cell, item) for all places of a player's page.
template <typename Use>
void for_page(uint32_t player, int page, Use&& use) {
    const auto exists = [](int item) { return item < kPlaces + added_count() ? item : kNobody; };
    if (!pages.split) {
        for (int i = 0; i < kPlaces; ++i) use(kPlace[size_t(i)], exists(page * kPlaces + i));
    } else {
        for (size_t i = 0; i < kHalf; ++i) use(kPlace[size_t(kHalves[player][i])], page < 2 ? kHalves[size_t(page)][i] : exists(kPlaces + (page - 2) * kHalf + int(i)));
    }
}

int cell_of(const Memory& memory, uint32_t grid) { return int(memory.get(grid + Grid::kRow) * Grid::kColumns + memory.get(grid + Grid::kColumn)); }
void set_cell(const Memory& memory, uint32_t grid, int cell) { memory.set(grid + Grid::kColumn, uint32_t(cell % Grid::kColumns)), memory.set(grid + Grid::kRow, uint32_t(cell / Grid::kColumns)); }

// The small picture that the mod has for a form, in its folder Forms/<number>_<name>/CharacterSelect. 0 without one.
uint32_t own_picture(uint8_t* base, const rb2::modloader::AddedForm& form) {
    static std::map<const rb2::modloader::AddedForm*, uint32_t> textures;
    const auto [place, is_new] = textures.try_emplace(&form, 0);
    if (!is_new) return place->second;
    std::error_code error;
    for (const auto& folder : std::filesystem::directory_iterator(form.form->mod->folder / "Forms", error)) {
        const std::string name = rb2::modloader::utf8(folder.path().filename());
        uint32_t number = 0;
        if (std::from_chars(name.data(), name.data() + name.size(), number).ec != std::errc{} || number != form.form->number) continue;
        const std::string digits = std::to_string(number);
        const auto file = folder.path() / "CharacterSelect" / ("chara_chips_" + std::string(3 - std::min<size_t>(digits.size(), 3), '0') + digits + ".png");
        if (!std::filesystem::is_regular_file(file, error)) continue;
        try {
            constexpr uint32_t kSize = 64;
            const auto pixels = rb2::modloader::read_png(file, kSize, kSize);
            const Texture texture = new_texture(base, kSize, kSize, false);
            if (texture.at) std::ranges::copy(pixels, base + texture.pixels), place->second = texture.at;
        } catch (const std::exception& problem) {
            REXLOG_WARN("{}: {}", rb2::modloader::utf8(file), problem.what());
        }
    }
    return place->second;
}

// Puts the pages into the game's table and pictures.
void fill(PPCContext& ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t table = memory.get(pages.shared + Grid::kTable), pictures = memory.get(memory.get(pages.shared + Grid::kPictures) + 8) + 0x130, pack = memory.get(memory.get(kChips) + kPack);
    if (!pages.changed) {
        std::copy_n(base + table, pages.table.size(), pages.table.begin());
        for (uint32_t i = 0; i < kPlaces; ++i) pages.pictures[i] = memory.get(pictures - i * 4);
    }
    pages.items.fill(kNobody);
    for (uint32_t player = 0; player < (pages.split ? 2 : 1); ++player) for_page(player, pages.page[player], [&](int cell, int item) { pages.items[size_t(cell)] = item; });
    const auto by_number = [&](uint32_t number) { return call(get_picture, ctx, base, {pack, number, 0x54583244}); };  // TX2D
    constexpr uint32_t kQuestionMark = 102;
    pages.shown = pages.table;
    for (uint32_t i = 0; i < kPlaces; ++i) {
        const size_t cell = size_t(kPlace[i]);
        const int item = pages.items[cell];
        const auto* const form = added_at(item);
        pages.shown[cell] = form ? uint8_t(form->donor) : item >= 0 ? pages.table[size_t(kPlace[size_t(item)])] : 0xFF;
        const uint32_t own = form ? own_picture(base, *form) : 0;
        memory.set(pictures - i * 4, own ? own : form ? by_number(form->icon) : item >= 0 ? pages.pictures[size_t(item)] : by_number(kQuestionMark));
    }
    std::ranges::copy(pages.shown, base + table);
    pages.changed = pages.shown != pages.table;
    pages.fresh.fill(true);
}

// Turns to the page with an item of a player and puts the cursor on it.
void find_item(const Memory& memory, uint32_t grid, uint32_t player, int item) {
    for (int page = page_count() - 1; page >= 0; --page)
        for_page(player, page, [&](int cell, int there) {
            if (there == item) set_page(player, page), set_cell(memory, grid, cell);
        });
}

void turn_to(PPCContext& ctx, uint8_t* base, uint32_t grid, uint32_t player, int page) {
    constexpr uint32_t kComesIn = 0x820C4464;
    const Memory memory{base};
    set_page(player, page);
    fill(ctx, base);
    int first = -1;
    for_page(player, page, [&](int cell, int item) { if (first < 0 && item >= 0) first = cell; });
    if (pages.items[size_t(cell_of(memory, grid))] < 0) set_cell(memory, grid, first);
    if (pages.split) return;
    for (const uint32_t layout : {memory.get(grid + Grid::kLayout), memory.get(pages.shared + Grid::kPictures)}) call(play_animation, ctx, base, {memory.get(layout + 16), kComesIn});
    memory.set(grid + Grid::kOpen, 0), memory.set(grid + Grid::kResting, 0);  // no keys until the animation is over
}

// Makes the player's row of choices, the name and the big picture follow the cursor, as the game does after a step.
void show_again(PPCContext& ctx, uint8_t* base, uint32_t grid, uint32_t player) {
    const Memory memory{base};
    const uint32_t column = memory.get(grid + Grid::kColumn), line = memory.get(grid + Grid::kRow), row = choice_row(memory, player), side = pages.shared + 104 + player * 12;
    call(show_cell, ctx, base, {grid, column, line});
    const uint32_t character = memory.get(grid + Grid::kCharacter);
    memory.set(row, 1), memory.set16(row + 4, uint16_t(character)), memory.set16(row + 6, 0xFFFF);
    for (const uint32_t at : {9, 10, 11, 15, 16, 17}) base[row + at] = 0;
    base[row + 13] = uint8_t(column), base[row + 14] = uint8_t(line);
    const bool somebody = int32_t(character) >= 0 && memory.get(memory.get(memory.get(kUnlocked)) + character * 232 + 32) & 1;
    memory.set(side, somebody ? character : uint32_t(-1)), memory.set(side + 4, somebody ? 0 : uint32_t(-1)), memory.set(side + 8, !somebody);
}

int own_item(int cell) {  // on the game's own page
    const auto place = std::ranges::find(kPlace, cell);
    return place == kPlace.end() ? kNobody : int(place - kPlace.begin());
}
int item_under(const Memory& memory, uint32_t grid) { return pages.changed ? pages.items[size_t(cell_of(memory, grid))] : own_item(cell_of(memory, grid)); }

// The "Sparking! ZERO" style: a step in the list, which the grid follows. Characters are four in a row, LB and RB change the tab.
constexpr int kListColumns = 4;
int list_step(uint8_t* base, int item, uint32_t buttons, uint32_t directions) {
    const auto& own = GameItems(base);
    const bool added = item >= kPlaces;
    if (const int step = bool(buttons & kShoulderRight) - bool(buttons & kShoulderLeft)) {
        const std::array firsts{0, kPlaces, kPlaces + FirstGameItems(), kPlaces + added_count()};  // of the tabs, and the end
        int tab = item < firsts[1] ? 0 : item < firsts[2] ? 1 : 2;
        do tab = (tab + step + 3) % 3;
        while (firsts[size_t(tab)] == firsts[size_t(tab) + 1]);
        return tab ? firsts[size_t(tab)] : own[0];
    }
    const int begin = item < kPlaces + FirstGameItems() ? kPlaces : kPlaces + FirstGameItems();
    const int count = !added ? kPlaces : begin == kPlaces && FirstGameItems() ? FirstGameItems() : added_count() - FirstGameItems(), rows = (count + kListColumns - 1) / kListColumns;
    int at = added ? item - begin : int(std::ranges::find(own, item) - own.begin());
    if (at >= count) at = 0;
    if (const int step = bool(directions & kRight) - bool(directions & kLeft)) at = (at + step + count) % count;
    if (const int step = bool(directions & kDown) - bool(directions & kUp)) at = std::min((at / kListColumns + step + rows) % rows * kListColumns + at % kListColumns, count - 1);
    return added ? begin + at : own[size_t(at)];
}

// The grid of a player, once per frame: (grid).
extern Hook grid_tick;
void GridTick(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t grid = ctx.r3.u32, player = memory.get(grid + Grid::kPlayer), input = memory.get(grid + Grid::kInput), mode = memory.get(memory.get(kSelection) + 4);
    if ((!added_count() && !SparkingScreen()) || mode == 5 || mode == 6 || player > 1 || !input) return pages.here.fill(false), grid_tick.game(ctx, base);  // 5 and 6 are online
    const uint32_t shared = memory.get(grid + Grid::kShared);
    if (shared != pages.shared || (pages.changed && !std::equal(pages.shown.begin(), pages.shown.end(), base + memory.get(shared + Grid::kTable)))) pages = {}, pages.shared = shared;
    pages.grids[player] = grid;
    const bool here = memory.get(grid + Grid::kState) <= 1, opens = here && !pages.here[player], active = here && !opens && memory.get(grid + Grid::kOpen);
    pages.here[player] = here;
    const bool both = pages.here[0] && pages.here[1];
    const auto split = [&](bool on) {
        pages.split = on;
        for (uint32_t i = 0; i < 2; ++i)
            if (pages.here[i]) find_item(memory, pages.grids[i], i, pages.item[i]);
        fill(ctx, base);
    };
    if (opens) {
        // Back from a later menu or a fight, while the other player may have turned to another page.
        const auto* const choice = GetAddedChoice(base, choice_row(memory, player));
        int& item = pages.item[player];
        if (item == kUnknown) item = choice ? item_of(choice) : FirstGameSelect() && FirstGameItems() ? kPlaces : own_item(cell_of(memory, grid));
        if (item != item_under(memory, grid)) {
            if (both) split(true);
            else find_item(memory, grid, player, item), fill(ctx, base);
        } else if (pages.changed) fill(ctx, base);  // the game may have put its own pictures there again
    } else if (here) pages.item[player] = item_under(memory, grid);
    if (pages.split && (!both || (pages.page[0] == 0 && pages.page[1] == 1))) split(false);

    const std::array<uint32_t, 4> keys{input + 4, input + 16, input + 20, input + 24};
    if (active) {
        const uint32_t buttons = memory.get(keys[0]), directions = memory.get(keys[1]), column = memory.get(grid + Grid::kColumn), line = memory.get(grid + Grid::kRow);
        const bool confirm = memory.get(keys[2]), cancel = memory.get(keys[3]), away = pages.page[player] != home(player);
        if (SparkingScreen() && ViewMenu(player, buttons, directions, confirm, cancel)) {
            if (buttons || directions || confirm || cancel) call(move_sound, ctx, base, {grid});
            for (const uint32_t key : keys) memory.set(key, 0);
            return grid_tick.game(ctx, base);
        }
        const int item = pages.item[player], next = SparkingScreen() && !confirm && !cancel ? list_step(base, item, buttons, directions) : item;
        if (SparkingScreen() && !confirm && !cancel && !(buttons & kRandom)) memory.set(keys[0], 0), memory.set(keys[1], 0);
        if (next != item) {
            if (both && !pages.split && (next >= kPlaces) != (pages.page[player] > 0)) split(true);
            find_item(memory, grid, player, next);
            fill(ctx, base);
            pages.fresh.fill(false), pages.fresh[player] = true;
            call(move_sound, ctx, base, {grid});
        } else if (SparkingScreen() && !confirm && !cancel && !(buttons & kRandom)) {
        } else if (const int step = bool(buttons & kShoulderRight) - bool(buttons & kShoulderLeft); step && !confirm && !cancel) {
            if (both && !pages.split) split(true);
            turn_to(ctx, base, grid, player, (pages.page[player] + step + page_count()) % page_count());
            call(move_sound, ctx, base, {grid});
            for (const uint32_t key : keys) memory.set(key, 0);
        } else if (away && !confirm && (cancel || buttons & kRandom)) {
            turn_to(ctx, base, grid, player, home(player));
            if (cancel) call(back_sound, ctx, base, {grid}), memory.set(keys[3], 0);
            else memory.set(grid + Grid::kOpen, 1);
        } else if (confirm) {
            const auto* const form = added_at(pages.item[player]);
            pages.picked[player] = picking = form;
            if (form) SetAddedChoice(base, choice_row(memory, player), *form);
        } else if (pages.split && !(directions & (kUp | kDown))) {
            // The game goes round at the ends of the whole grid. From here its step ends in the player's own half.
            const uint32_t edge = line == 0 || line == 3 ? 1 : 0;
            if (player == 0 && column == 8 && directions & kRight) memory.set(grid + Grid::kColumn, 17);
            if (player == 0 && column == edge && directions & kLeft) memory.set(grid + Grid::kColumn, 9);
            if (player == 1 && column == 9 && directions & kLeft) memory.set(grid + Grid::kColumn, 0);
            if (player == 1 && column == 17 - edge && directions & kRight) memory.set(grid + Grid::kColumn, 8);
        }
    }
    const uint32_t before = memory.get(grid + Grid::kNext);
    grid_tick.game(ctx, base);
    picking = false;
    if (!here || memory.get(grid + Grid::kNext) != before) return;
    const int item = item_under(memory, grid);
    const auto* const form = added_at(item);
    if (pages.fresh[player]) show_again(ctx, base, grid, player);
    if (form && (pages.fresh[player] || item != pages.item[player])) ShowCharacter(ctx, base, grid, *form);
    pages.fresh[player] = false;
    pages.item[player] = item;
}
Hook grid_tick{0x822ACC18, GridTick};

// Back from the menu of costumes: (menu). To the strip of forms if there is one, but not from a page of added characters.
extern Hook costume_back;
void CostumeBack(PPCContext& __restrict ctx, uint8_t* base) {
    const uint32_t player = Memory{base}.get(ctx.r3.u32 + Grid::kPlayer);
    picking = player < 2 && pages.picked[player];
    costume_back.game(ctx, base);
    picking = false;
}
Hook costume_back{0x822B0928, CostumeBack};

// The costume that somebody wore last: the menu of costumes starts with it, also the next time the game runs.
Hook next_costume{0x822A67D0, nullptr};  // (character of the game, costume, 1 for the one before)
struct CostumeMemory {
    std::map<std::string, uint32_t> worn;  // by number, and for added characters by number and mod
    static std::filesystem::path file() { return GetUltimateFile("last_costumes.txt"); }
    CostumeMemory() {
        std::ifstream in(file());
        std::string name;
        for (uint32_t costume; in >> costume && std::getline(in >> std::ws, name);) worn[name] = costume;
    }
    void wear(const std::string& name, uint32_t costume) {
        const auto [known, fresh] = worn.try_emplace(name, 0);
        if (known->second == costume) return;
        known->second = costume;
        std::error_code error;
        std::filesystem::create_directories(file().parent_path(), error);
        std::ofstream out(file());
        for (const auto& [who, clothes] : worn) out << clothes << ' ' << who << '\n';
        if (!out) REXLOG_WARN("the last costumes cannot be saved");
    }
};
CostumeMemory& costume_memory() {
    static CostumeMemory memory;
    return memory;
}
std::string wearer(uint8_t* base, uint32_t row) {
    const auto* const form = GetAddedChoice(base, row);
    return form ? std::to_string(form->form->number) + ' ' + form->form->mod->manifest.id : std::to_string(Memory{base}.get16(row + 4));
}

struct CostumeMenuParts {
    static constexpr uint32_t kOpen = 0x5C, kCostume = 0x84;
    static constexpr uint32_t kOwnSet = 8, kRowCostume = 11;  // of the row
};
extern Hook open_costumes, costumes_tick;
void OpenCostumes(PPCContext& __restrict ctx, uint8_t* base) {  // (menu, where from)
    const Memory memory{base};
    const uint32_t player = memory.get(ctx.r3.u32 + Grid::kPlayer), row = player < 2 ? choice_row(memory, player) : 0;
    if (row && !(memory.get(row) & CostumeMenuParts::kOwnSet)) {
        const auto& worn = costume_memory().worn;
        const auto last = worn.find(wearer(base, row));
        // Only one that is there and unlocked.
        for (uint32_t costume = 0, i = 0; last != worn.end() && i < 16; ++i) {
            if (costume == last->second) base[row + CostumeMenuParts::kRowCostume] = uint8_t(costume);
            costume = call(next_costume, ctx, base, {memory.get16(row + 4), costume, 0});
        }
    }
    open_costumes.game(ctx, base);
}
Hook open_costumes{0x822AFF18, OpenCostumes};
void CostumesTick(PPCContext& __restrict ctx, uint8_t* base) {  // (menu)
    const Memory memory{base};
    const uint32_t menu = ctx.r3.u32, player = memory.get(menu + Grid::kPlayer), row = player < 2 ? choice_row(memory, player) : 0;
    const uint32_t before = memory.get(menu + CostumeMenuParts::kCostume);
    costumes_tick.game(ctx, base);
    if (const uint32_t now = memory.get(menu + CostumeMenuParts::kCostume); row && now != before && now < 16 && !(memory.get(row) & CostumeMenuParts::kOwnSet)) costume_memory().wear(wearer(base, row), now);
}
Hook costumes_tick{0x822AF0E8, CostumesTick};

// Writes the lines of the menu of costumes: (menu). "Costume %d" comes from the game's table of texts; a mod's own name takes its place meanwhile.
extern Hook costume_lines;
Hook menu_texts{0x822AB088, nullptr};  // (what the menus share)
void CostumeLines(PPCContext& __restrict ctx, uint8_t* base) {
    constexpr uint32_t kMenuShared = 48, kCostume = 132, kTextPlace = 0x3A0, kLongest = 64;
    const Memory memory{base};
    const uint32_t menu = ctx.r3.u32, player = memory.get(menu + Grid::kPlayer), row = player < 2 ? choice_row(memory, player) : 0;
    const auto* const added = row ? GetAddedChoice(base, row) : nullptr;
    const std::string name = GetAddedCharacters() && row ? GetAddedCharacters()->costume_name(added ? added->id : memory.get16(row + 4), memory.get(menu + kCostume) + 1) : "";
    const uint32_t texts = name.empty() ? 0 : call(menu_texts, ctx, base, {memory.get(menu + kMenuShared)});
    if (!texts) return costume_lines.game(ctx, base);
    static const uint32_t room = rex::kernel::ThreadState::Get()->GetAddressSpace()->SystemHeapAlloc(2 * 2 * (kLongest + 2), 16);
    const uint32_t line = room + player * 2 * (kLongest + 2);
    write_text(base, line, name, kLongest);
    const uint32_t before = memory.get(texts + kTextPlace);
    memory.set(texts + kTextPlace, line - texts);
    costume_lines.game(ctx, base);
    memory.set(texts + kTextPlace, before);
}
Hook costume_lines{0x822B0128, CostumeLines};

// Whether somebody is in the team already: (rows, character, player). The game would take an added character for the one whose place it has.
extern Hook in_team;
void InTeam(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t rows = ctx.r3.u32, character = ctx.r4.u32, player = ctx.r5.u32;
    if (!added_count() || player > 1 || !pages.grids[player]) return in_team.game(ctx, base);
    const auto* const form = pages.here[player] ? added_at(item_under(memory, pages.grids[player])) : nullptr;
    const uint32_t count = call(team_size, ctx, base, {rows, player}), now = memory.get(rows + (player + 94) * 4);
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t row = member_row(memory, player, i), member = uint32_t(int32_t(int16_t(memory.get16(row + 4))));
        if (i == now) continue;
        if (member == uint32_t(-1)) break;
        // As with the game's own characters, one form of a character keeps out the others.
        const auto* const other = GetAddedChoice(base, row);
        if (form && other ? form->form->character == other->form->character : !form && !other && call(same_fighter, ctx, base, {member, character})) return void(ctx.r3.u64 = 1);
    }
    ctx.r3.u64 = 0;
}
Hook in_team{0x822A60D0, InTeam};

// The picture of a member of the team: (menu, member). There are only those of the game's characters.
extern Hook team_card;
void TeamCard(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t row = member_row(memory, memory.get(ctx.r3.u32 + Grid::kPlayer), ctx.r4.u32);
    const auto* const added = GetAddedChoice(base, row);
    const uint16_t character = memory.get16(row + 4);
    if (added) memory.set16(row + 4, uint16_t(added->icon));
    team_card.game(ctx, base);
    memory.set16(row + 4, character);
}
Hook team_card{0x822B6C70, TeamCard};

// The menus of a team and of a tournament, which show the member under the cursor or on OK the first one: (menu). The game knows an
// added character only as the one that it starts from.
constexpr uint32_t kTeamSlot = 156, kTournamentSlot = 160;
template <Hook* hook, uint32_t kSlot>
void ShowMember(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t menu = ctx.r3.u32, player = memory.get(menu + Grid::kPlayer), slot = memory.get(menu + kSlot);
    const uint32_t count = kSlot == kTeamSlot ? 5 : 4u << memory.get(memory.get(kSelection) + 396);
    PPCContext own = ctx;
    hook->game(ctx, base);
    const auto* const added = GetAddedChoice(base, member_row(memory, player, slot < count ? slot : 0));
    if (added && memory.get(memory.get(menu + Grid::kShared) + 104 + player * 12) == added->donor) ShowCharacter(own, base, menu, *added);
}
extern Hook team_choice, team_chosen, tournament_choice, tournament_chosen;
Hook team_choice{0x822B7478, ShowMember<&team_choice, kTeamSlot>}, team_chosen{0x822B6D80, ShowMember<&team_chosen, kTeamSlot>};
Hook tournament_choice{0x822B91B8, ShowMember<&tournament_choice, kTournamentSlot>}, tournament_chosen{0x822B8928, ShowMember<&tournament_chosen, kTournamentSlot>};

// Makes the fighters of a fight: (fight). Those of a tournament come from its own table, two sides of five, which knows only the
// character that an added one starts from.
extern Hook make_fighters;
void MakeFighters(PPCContext& __restrict ctx, uint8_t* base) {
    constexpr uint32_t kTournament = 0x8264C3B8, kFight = 384, kEntry = 12, kCharacter = 1, kRow = 11;
    const Memory memory{base};
    std::vector<uint32_t> changed, others;
    std::vector<const rb2::modloader::AddedForm*> forms;
    if (const uint32_t table = memory.get(kTournament)) {
        for (uint32_t entry = table + kFight; entry < table + kFight + 10 * kEntry; entry += kEntry) {
            const uint32_t row = memory.get(kSelection) + 16 + base[entry + kRow] * 20;
            const auto* const added = GetAddedChoice(base, row);
            if (added && base[entry + kCharacter] == memory.get16(row + 4)) forms.push_back(added), changed.push_back(entry);
            else others.push_back(base[entry + kCharacter]);
        }
        if (GetAddedCharacters()) SeatForFight(base, forms, others);
        for (size_t i = 0; i < changed.size(); ++i) base[changed[i] + kCharacter] = uint8_t(forms[i]->id);
    }
    make_fighters.game(ctx, base);
    for (const uint32_t entry : changed) base[entry + kCharacter] = uint8_t(memory.get16(memory.get(kSelection) + 16 + base[entry + kRow] * 20 + 4));
}
Hook make_fighters{0x822BFC98, MakeFighters};

Hook* const all[] = {&make_fighters, &team_size, &same_fighter, &in_team, &team_card, &team_choice, &team_chosen, &tournament_choice, &tournament_chosen, &play_animation, &get_picture, &back_sound, &show_cell, &grid_tick, &costume_back, &costume_lines, &next_costume, &open_costumes, &costumes_tick, &menu_texts};

}  // namespace

std::span<Hook* const> CharacterSelectHooks() { return all; }

int AddedItems() { return added_count(); }
int FirstGameItems() { return int(std::ranges::count(added_items(), true, &rb2::modloader::AddedForm::first_game)); }

int ItemUnderCursor(uint8_t* base, uint32_t player) { return pages.grids[player] ? item_under(Memory{base}, pages.grids[player]) : kNobody; }

const std::array<int, kGameItems>& GameItems(uint8_t* base) {
    static std::array<int, kGameItems> items;
    const Memory memory{base};
    const auto number = [&](int item) { return pages.changed ? pages.table[size_t(kPlace[size_t(item)])] : base[memory.get(pages.shared + Grid::kTable) + uint32_t(kPlace[size_t(item)])]; };
    std::ranges::copy(std::views::iota(0, kPlaces), items.begin());
    std::ranges::stable_sort(items, {}, number);
    return items;
}

uint32_t ItemPicture(PPCContext& ctx, uint8_t* base, int item) {
    const Memory memory{base};
    if (const auto* const form = added_at(item)) {
        const uint32_t own = own_picture(base, *form);
        return own ? own : call(get_picture, ctx, base, {memory.get(memory.get(kChips) + kPack), form->icon, 0x54583244});
    }
    return pages.changed ? pages.pictures[size_t(item)] : memory.get(memory.get(memory.get(pages.shared + Grid::kPictures) + 8) + 0x130 - uint32_t(item) * 4);
}

bool ItemOpen(uint8_t* base, int item) {
    const Memory memory{base};
    const auto* const form = added_at(item);
    const uint32_t number = form ? form->donor : pages.changed ? pages.table[size_t(kPlace[size_t(item)])] : base[memory.get(pages.shared + Grid::kTable) + uint32_t(kPlace[size_t(item)])];
    return number >= 100 || memory.get(memory.get(memory.get(kUnlocked)) + number * 232 + 32) & 1;  // from 100 on: the one for a random character
}

uint32_t OneForm(uint8_t* base, uint32_t character) {
    static uint32_t record = 0;
    if (!picking) return 0;
    if (!record) record = rex::kernel::ThreadState::Get()->GetAddressSpace()->SystemHeapAlloc(64, 16);
    const Memory memory{base};
    memory.set(record + 8, 1), memory.set(record + 16, character);
    return record;
}

std::string PageText(uint32_t player) {
    if (!pages.here[player] || (player && pages.here[0] && !pages.split)) return {};
    return std::string(PlayStationIcons() ? "L1 / R1   Page " : "LB / RB   Page ") + std::to_string(pages.page[player] + 1) + " / " + std::to_string(page_count());
}
