#include "character_list.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <string_view>

#include <rex/kernel/heap.h>
#include <rex/kernel/thread_state.h>

#include "character_select.h"
#include "pc_menu.h"
#include "select_fighters.h"
#include "world_draw.h"

namespace {

constexpr uint32_t kDrawList = 10;  // of the menus
constexpr float kMargin = 52, kTop = 148, kStep = 78, kSize = 70, kBottom = 612, kScreen = 1280, kNames = 400;
constexpr int kColumns = 4, kRows = 6;

// A line in the game's font.
Hook new_text{0x8210DA20, nullptr}, draw_text{0x8210DB50, nullptr};
enum class Align : uint32_t { kLeft, kMiddle, kRight };
void write(PPCContext& ctx, uint8_t* base, float x, float y, float size, uint32_t argb, std::string_view text, Align align = Align::kLeft) {
    constexpr uint32_t kBytes = 112, kLongest = 60;
    static const uint32_t line = rex::kernel::ThreadState::Get()->GetAddressSpace()->SystemHeapAlloc(kBytes + (kLongest + 2) * 2, 16);
    const Memory memory{base};
    memory.set(line, 0x820C6604);
    call(new_text, ctx, base, {line});
    set_float(memory, line + 4, size), set_float(memory, line + 24, x), set_float(memory, line + 28, y);
    for (uint32_t corner = 8; corner <= 20; corner += 4) memory.set(line + corner, argb);
    memory.set(line + 40, uint32_t(align)), memory.set(line + 84, line + kBytes);
    std::memset(base + line + kBytes, 0, (kLongest + 2) * 2);
    memory.set16(line + kBytes, 0xFFFE);  // little-endian UTF-16
    for (uint32_t i = 0; i < std::min<size_t>(text.size(), kLongest); ++i) base[line + kBytes + 2 + i * 2] = uint8_t(text[i]);
    call(draw_text, ctx, base, {line, kDrawList});
}

struct Box {
    float x, y, width, height;
};
// Cut off above and below the list. With a texture the whole of it is on the box.
void add_box(std::vector<Corner>& corners, const Box& box, uint32_t argb) {
    const float top = std::max(box.y, kTop - 4), bottom = std::min(box.y + box.height, kBottom + 4);
    if (top >= bottom) return;
    const float v0 = (top - box.y) / box.height, v1 = (bottom - box.y) / box.height;
    corners.insert(corners.end(), {{{box.x, top, 0}, argb, 0, v0}, {{box.x + box.width, top, 0}, argb, 1, v0}, {{box.x + box.width, bottom, 0}, argb, 1, v1}, {{box.x, bottom, 0}, argb, 0, v1}});
}
void draw_boxes(PPCContext& ctx, uint8_t* base, const std::vector<Corner>& corners, uint32_t texture = 0) { draw(ctx, base, kDrawList, texture, corners, {.over = true, .flat = true}); }

constexpr const char* kStages[] = {"Wasteland", "Rocky Land", "Planet Namek", "Ruined Planet Namek", "Ruined City", "Cell Game Arena", "Island", "World Tournament Stage", "Supreme Kai's World", "Cave", "Temple", "Glacier", "Underworld", "Planet"};
struct {
    int player = -1, row = 0;  // -1: closed
} view_menu;

int frame = 0;
struct List {
    int last = -2, age = 0;        // the last picture in which it was there, and for how many
    float scroll = 0, x = 0, y = 0;  // how far it is moved up; where the cursor is
} lists[2];

// Each of the players' grids, once per frame: (grid).
extern Hook draw_grid;
void DrawGrid(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t grid = ctx.r3.u32, player = memory.get(grid + 56), state = memory.get(grid + 60);
    constexpr uint32_t kChoosing = 2, kGone = 4;
    if (!SparkingScreen() || player > 1) {
        PPCContext own = ctx;
        draw_grid.game(ctx, base);
        if (const std::string page = player > 1 ? "" : PageText(player); !page.empty()) write(own, base, 74 + float(player) * 200, 644, .5f, 0xFFFFFFFF, page);
        return;
    }
    if (state >= kGone) return;
    List& list = lists[player];
    const bool is_new = list.last < frame - 1;
    list.age = is_new ? 0 : list.age + 1, list.last = frame;

    const int item = ItemUnderCursor(base, player);
    const bool added = item >= kGameItems, first_game = added && item < kGameItems + FirstGameItems();
    const int begin = kGameItems + (first_game ? 0 : FirstGameItems());
    const auto& own = GameItems(base);
    const int count = first_game ? FirstGameItems() : added ? AddedItems() - FirstGameItems() : kGameItems, at = added ? item - begin : int(std::ranges::find(own, item) - own.begin());
    const int rows = (std::max(count, kColumns * kRows) + kColumns - 1) / kColumns, row = at / kColumns;
    const float goal = std::clamp(float(row) - 2, 0.f, float(rows - kRows)) * kStep, left = player ? kScreen - kMargin - kStep * kColumns : kMargin;
    list.scroll = is_new ? goal : list.scroll + (goal - list.scroll) * .28f;
    const float x = float(at % kColumns) * kStep, y = float(row) * kStep;
    list.x = is_new ? x : list.x + (x - list.x) * .45f, list.y = is_new ? y : list.y + (y - list.y) * .45f;
    const float shown = std::min(1.f, float(list.age) / 16) * (state < kChoosing ? 1.f : .4f), pulse = .5f + .5f * std::sin(float(frame) * .1f);

    std::vector<Corner> boxes;
    add_box(boxes, {left - 12, kTop - 4, kStep * kColumns + 26, kBottom - kTop + 8}, color({.02f, .03f, .08f}, .55f * shown));
    for (int i = count; i < rows * kColumns; ++i) add_box(boxes, {left + float(i % kColumns) * kStep, kTop + float(i / kColumns) * kStep - list.scroll, kSize, kSize}, color({1, 1, 1}, .1f * shown));
    const Vec light = player ? Vec{.25f, .6f, 1} : Vec{1, .55f, .1f};
    const Box cursor{left + list.x - 5, kTop + list.y - list.scroll - 5, kSize + 10, kSize + 10};
    add_box(boxes, cursor, color(light, (.7f + .3f * pulse) * shown));
    if (rows > kRows) {
        const float whole = kBottom - kTop, bar = whole * kRows / float(rows);
        add_box(boxes, {left + kStep * kColumns + 4, kTop, 5, whole}, color({1, 1, 1}, .15f * shown));
        add_box(boxes, {left + kStep * kColumns + 4, kTop + list.scroll / (float(rows) * kStep) * whole, 5, bar}, color(light, .9f * shown));
    }
    draw_boxes(ctx, base, boxes);
    for (int i = 0; i < count; ++i) {
        const Box box{left + float(i % kColumns) * kStep, kTop + float(i / kColumns) * kStep - list.scroll, kSize, kSize};
        if (box.y > kBottom || box.y + kSize < kTop) continue;
        const int here = added ? begin + i : own[size_t(i)];
        std::vector<Corner> picture;
        add_box(picture, box, color({1, 1, 1}, (ItemOpen(base, here) ? 1.f : .18f) * shown));
        draw_boxes(ctx, base, picture, ItemPicture(ctx, base, here));
    }

    const auto tab = [&](float from, std::string_view name, bool chosen) { write(ctx, base, left + from, 96, .62f, chosen ? color({1, 1, 1}, shown) : color({.6f, .6f, .65f}, .8f * shown), name); };
    tab(0, "Characters", !added);
    float right = FirstGameItems() ? 146 : 170;
    if (FirstGameItems()) tab(right, "RB1", first_game), right += 52;
    if (AddedItems() > FirstGameItems()) tab(right, "Add-ons", added && !first_game), right += 98;
    if (AddedItems()) write(ctx, base, left + right, 101, .4f, color({.8f, .8f, .8f}, shown), PlayStationIcons() ? "L1 / R1" : "LB / RB");
    const bool open = view_menu.player == int(player);
    constexpr float kWide = 370;
    const float side = player ? left - kWide - 30 : left + kStep * kColumns + 40;
    if (!open) return write(ctx, base, player ? left : left + 60, 616, .45f, color({.85f, .85f, .85f}, shown), PlayStationIcons() ? "Triangle: Stage and pose" : "Y: Stage and pose");
    const SelectView view = GetSelectView();
    std::vector<Corner> back;
    add_box(back, {side, 470, kWide, 110}, color({.02f, .03f, .08f}, .8f));
    add_box(back, {side, 482 + float(view_menu.row) * 46, kWide, 40}, color(light, .75f));
    draw_boxes(ctx, base, back);
    write(ctx, base, side + 14, 490, .55f, 0xFFFFFFFF, "Stage"), write(ctx, base, side + kWide - 14, 490, .55f, 0xFFFFFFFF, kStages[view.stage], Align::kRight);
    write(ctx, base, side + 14, 536, .55f, 0xFFFFFFFF, "Pose"), write(ctx, base, side + kWide - 14, 536, .55f, 0xFFFFFFFF, view.at_ease ? "Stand Loop" : "Ground Stance", Align::kRight);
}
Hook draw_grid{0x822ACCF0, DrawGrid};

// The menus after the list, each once per frame: (menu). The fighters make room for them.
int menu_last[2] = {-2, -2};
template <Hook* menu>
void DrawMenu(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t side = memory.get(ctx.r3.u32 + 56), state = memory.get(ctx.r3.u32 + 60);
    if (side < 2 && state < 4) menu_last[side] = frame;
    menu->game(ctx, base);
}
extern Hook draw_costumes, draw_forms, draw_attacks, draw_team;
Hook draw_costumes{0x822AFAE8, DrawMenu<&draw_costumes>}, draw_forms{0x822B3970, DrawMenu<&draw_forms>}, draw_attacks{0x822B5268, DrawMenu<&draw_attacks>}, draw_team{0x822B64E0, DrawMenu<&draw_team>};

bool there(uint32_t player) { return lists[player].last >= frame - 2; }

// Puts the lines with the name and the form of a side in their place: (lines, draw list). Beside the list, where there is one.
extern Hook place_names;
void PlaceNames(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t names = ctx.r3.u32, side = memory.get(names + 28);
    place_names.game(ctx, base);
    if (!SparkingScreen() || side > 1 || !there(side)) return;
    for (const uint32_t line : {memory.get(names + 16), memory.get(names + 20)}) set_float(memory, line + 24, side ? kScreen - kNames : kNames);
}
Hook place_names{0x82377F88, PlaceNames};

// The small pictures of the grid, once per frame: (screen).
extern Hook draw_pictures;
void DrawPictures(PPCContext& __restrict ctx, uint8_t* base) {
    if (!SparkingScreen()) return draw_pictures.game(ctx, base);
    ++frame;
    constexpr float kWidth = kMargin + kStep * kColumns, kMenuWidth = 580;
    const auto taken = [&](uint32_t player) { return there(player) ? kWidth : menu_last[player] >= frame - 2 ? kMenuWidth : 0; };
    SetFightersRoom(taken(0), kScreen - taken(1));
    if (view_menu.player >= 0 && !there(uint32_t(view_menu.player))) view_menu.player = -1;
}
Hook draw_pictures{0x822A9308, DrawPictures};

Hook* const all[] = {&new_text, &draw_text, &draw_grid, &place_names, &draw_costumes, &draw_forms, &draw_attacks, &draw_team, &draw_pictures};

}  // namespace

std::span<Hook* const> CharacterListHooks() { return all; }

bool ViewMenu(uint32_t player, uint32_t buttons, uint32_t directions, bool confirm, bool cancel) {
    constexpr uint32_t kY = 0x10;
    const bool y = buttons & kY;
    if (view_menu.player < 0 && y) return view_menu = {int(player), 0}, true;
    if (view_menu.player != int(player)) return false;
    SelectView view = GetSelectView();
    if (y || confirm || cancel) return view_menu.player = -1, SetSelectView(view, true), true;
    if (directions & (kUp | kDown)) view_menu.row ^= 1;
    if (const int step = bool(directions & kRight) - bool(directions & kLeft); step && view_menu.row == 1) view.at_ease = !view.at_ease;
    else if (step) view.stage = (view.stage + step + int(std::size(kStages))) % int(std::size(kStages));
    if (directions & (kLeft | kRight)) SetSelectView(view, false);
    return true;
}
