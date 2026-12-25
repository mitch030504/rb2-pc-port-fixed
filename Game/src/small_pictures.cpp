#include "small_pictures.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include <rex/kernel/heap.h>
#include <rex/kernel/thread_state.h>
#include <rex/logging/log_category.h>

#include "../../PortNative/paths.h"
#include "../../PortNative/picture.h"
#include "character_select.h"
#include "world_draw.h"

namespace {

using rb2::modloader::AddedForm;
constexpr uint32_t kFirstNumber = 0x1000, kSelection = 0x8264C39C, kTexture = 0x54583244;  // TX2D

// Whose pictures the game asks for now, one after the other; null for its own characters.
std::vector<const AddedForm*> chart_heads, ranking;

const AddedForm* form_with(uint32_t number) {
    const auto* const added = GetAddedCharacters();
    return added && number - kFirstNumber < added->forms().size() ? &added->forms()[number - kFirstNumber] : nullptr;
}

// "chara_chips_005" of "chara_chips_005.png", or empty.
std::string name_of(uint8_t* base, uint32_t package, uint32_t number) {
    const Memory memory{base};
    if (number >= memory.get(package + 216)) return {};
    const std::string name = reinterpret_cast<const char*>(base + memory.get(package + 204) + memory.get(memory.get(package + 208) + number * 32 + 8));
    return name.substr(0, name.find('.'));
}

// A character of the game that a mod changes, if this is a picture of it.
const AddedForm* edited_with(uint8_t* base, uint32_t package, uint32_t number, bool chart) {
    const auto* const added = GetAddedCharacters();
    if (added)
        for (const AddedForm& form : added->edited())
            if (form.id == number && (chart || name_of(base, package, number).ends_with(std::format("_{:03}", number)))) return &form;
    return nullptr;
}

// A texture with this picture, of the size of the game's one, or 0.
uint32_t texture_of(uint8_t* base, const std::filesystem::path& file, uint32_t game, bool round) {
    try {
        const Memory memory{base};
        const uint32_t size = memory.get(game + 52) + 16, width = memory.get16(size), height = memory.get16(size + 2);
        auto pixels = rb2::modloader::read_picture(file, width, height);
        if (round)
            for (uint32_t i = 0; i < width * height; ++i)
                if (std::hypot((i % width + 0.5) / width - 0.5, (i / width + 0.5) / height - 0.5) > 0.42) pixels[i * 4] = 0;
        const Texture texture = new_texture(base, width, height, false);
        if (texture.at) std::ranges::copy(pixels, base + texture.pixels);
        return texture.at;
    } catch (const std::exception& problem) {
        REXLOG_WARN("{}: {}", rb2::modloader::utf8(file), problem.what());
        return 0;
    }
}

// Modloader/CharacterSelect/<name of the game's texture>.png or .jpg, in any folder there. "<name>__tx2d_2" is only for number 2 of its package.
const std::map<std::string, std::filesystem::path>& loose_pictures() {
    static const auto all = [] {
        const std::filesystem::path folder = GetModloader() / "CharacterSelect";
        auto found = rb2::modloader::pictures_in(folder, folder);
        if (!found.empty()) REXLOG_INFO("mods: {} pictures for the menus in Modloader/CharacterSelect", found.size());
        return found;
    }();
    return all;
}

// The picture from there in the place of this one of the game, or the game's.
// shortcut: these textures stay in memory; if somebody replaces hundreds of large ones, free those of closed screens.
uint32_t loose_picture(uint8_t* base, uint32_t package, uint32_t number, uint32_t kind, uint32_t game) {
    const auto& files = loose_pictures();
    const Memory memory{base};
    if (files.empty() || !game || !memory.get(game + 52)) return game;  // or the texture has no picture (yet)
    uint32_t at = number;
    for (uint32_t i = 0, kinds = kind ? memory.get(package + 148) : 0; i < kinds; ++i) {  // the parts of a package are sorted by kind
        const uint32_t row = memory.get(package + 152) + i * 12;
        if (memory.get(row) == kind) break;
        at += memory.get(row + 8);
    }
    if (at >= memory.get(package + 216) || memory.get(memory.get(package + 208) + at * 32) != kTexture) return game;
    const std::string name = rb2::modloader::lower(name_of(base, package, at));
    auto file = files.find(std::format("{}__tx2d_{}", name, number));
    if (file == files.end()) file = files.find(name);
    if (file == files.end()) return game;
    static std::mutex mutex;
    static std::map<std::pair<std::filesystem::path, uint32_t>, uint32_t> known;  // by file and size
    const std::lock_guard lock(mutex);
    const auto [place, is_new] = known.try_emplace({file->second, memory.get(memory.get(game + 52) + 16)}, 0);
    if (is_new) place->second = texture_of(base, file->second, game, false);
    return place->second ? place->second : game;
}

// The mod's picture in the place of the game's with this number, or 0. It has the game's name with the number of the mod: chara_team_chips_304. Only those
// in the tournament's chart have a name that the first mods gave them, and are the usual small ones if there are none.
uint32_t own_picture(uint8_t* base, const AddedForm& form, uint32_t package, uint32_t number, uint32_t game, bool chart) {
    if (!Memory{base}.get(game + 52)) return 0;  // the texture has no picture (yet)
    static std::map<std::pair<const AddedForm*, std::string>, uint32_t> known;
    std::string name = chart ? "tenkaichi_chara_chips_" : name_of(base, package, number);
    name.resize(name.find_last_not_of("0123456789") + 1);
    const auto [place, is_new] = known.try_emplace({&form, name}, 0);
    if (!is_new) return place->second;
    auto file = GetAddedCharacters()->picture_file(form, name);
    const bool square = file.empty() && chart;
    if (square) file = GetAddedCharacters()->picture_file(form, "chara_chips_");
    if (!file.empty()) place->second = texture_of(base, file, game, square);  // the frame there is round
    return place->second;
}

// (package, number, "TX2D")
extern Hook get_picture;
void GetPicture(PPCContext& __restrict ctx, uint8_t* base) {
    const bool chart = !chart_heads.empty();
    const AddedForm* form = nullptr;
    if (auto* const list = chart ? &chart_heads : ranking.empty() ? nullptr : &ranking) form = list->front(), list->erase(list->begin());
    else form = form_with(ctx.r4.u32);
    if (!form) form = edited_with(base, ctx.r3.u32, ctx.r4.u32, chart);
    if (!form) {
        const uint32_t package = ctx.r3.u32, number = ctx.r4.u32, kind = ctx.r5.u32;
        get_picture.game(ctx, base);
        ctx.r3.u64 = loose_picture(base, package, number, kind, ctx.r3.u32);
        return;
    }
    ctx.r3.u64 = SmallPicture(ctx, base, ctx.r3.u32, *form, chart);
}
Hook get_picture{0x823BED78, GetPicture};

// The picture of one of those who take part, on the menu of a tournament: (menu, place).
extern Hook tournament_card;
void TournamentCard(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t row = memory.get(kSelection) + 16 + ctx.r4.u32 * 20;
    const auto* const added = ctx.r4.u32 < 16 ? GetAddedChoice(base, row) : nullptr;
    const uint16_t character = memory.get16(row + 4);
    if (added) memory.set16(row + 4, uint16_t(PictureNumber(*added)));
    tournament_card.game(ctx, base);
    memory.set16(row + 4, character);
}
Hook tournament_card{0x822B9820, TournamentCard};

// Who somebody in the tournament's chart is.
const AddedForm* contestant(uint8_t* base, uint32_t at) { return at ? GetAddedFighter(base, at + 264) : nullptr; }

// Puts somebody into the chart: (contestant, picture).
extern Hook chart_head;
void ChartHead(PPCContext& __restrict ctx, uint8_t* base) {
    chart_heads = {contestant(base, ctx.r3.u32)};
    chart_head.game(ctx, base);
    chart_heads.clear();
    SelectionDone();
}
Hook chart_head{0x8233F4A8, ChartHead};

// The list of who came how far, four at a time: (screen). Two functions fill it for the two kinds of tournaments and two when it is turned to other lines.
// They write the name of a character of the game, so they get one that has as many lines of name as the form.
template <Hook* kHook, bool kTurned = false>
void Ranking(PPCContext& __restrict ctx, uint8_t* base) {
    constexpr uint32_t kNames = 16, kFormNames = 80, kFrom = 496, kPlaces = 508, kAll = 176, kFirst = 21, kText = 84, kCharacter = 265, kLongest = 64;
    const Memory memory{base};
    const uint32_t screen = ctx.r3.u32, characters = memory.get(memory.get(memory.get(0x8264C3EC) + 52) + 4);
    std::array<const AddedForm*, 4> forms{};
    std::vector<std::pair<uint32_t, uint8_t>> before;
    ranking.clear();
    for (uint32_t i = 0; i < 4; ++i) {
        const int place = int8_t(base[screen + kPlaces + (kTurned ? memory.get(screen + kFrom) : 0) + i]);
        const uint32_t at = memory.get(memory.get(screen + kAll) + uint32_t(place + int(kFirst)) * 4);
        if (!at) continue;
        ranking.push_back(forms[i] = contestant(base, at));
        if (!forms[i]) continue;
        uint32_t like = 0;
        while (like < 99 && (memory.get(characters + like * 80 + 8) == ~0u) != forms[i]->form_name.empty()) ++like;
        before.emplace_back(at + kCharacter, base[at + kCharacter]);
        base[at + kCharacter] = uint8_t(like);
    }
    kHook->game(ctx, base);
    ranking.clear();
    for (const auto& [at, character] : before) base[at] = character;
    if (before.empty()) return;
    static const uint32_t room = rex::kernel::ThreadState::Get()->GetAddressSpace()->SystemHeapAlloc(4 * 2 * 2 * (kLongest + 2), 16);
    for (uint32_t i = 0; i < 4; ++i)
        for (const bool second : {false, true})
            if (const std::string name = !forms[i] ? "" : second ? forms[i]->form_name : forms[i]->name; !name.empty()) {
                const uint32_t text = room + (i * 2 + second) * 2 * (kLongest + 2);
                write_text(base, text, name, kLongest);
                memory.set(memory.get(screen + (second ? kFormNames : kNames) + i * 4) + kText, text);
            }
}
extern Hook ranking_one, ranking_two, ranking_one_turned, ranking_two_turned;
Hook ranking_one{0x8234FB98, Ranking<&ranking_one>}, ranking_two{0x82350150, Ranking<&ranking_two>};
Hook ranking_one_turned{0x82350380, Ranking<&ranking_one_turned, true>}, ranking_two_turned{0x82350BD0, Ranking<&ranking_two_turned, true>};

Hook* const all[] = {&get_picture, &tournament_card, &chart_head, &ranking_one, &ranking_two, &ranking_one_turned, &ranking_two_turned};

}  // namespace

uint32_t PictureNumber(const AddedForm& form) { return kFirstNumber + uint32_t(&form - GetAddedCharacters()->forms().data()); }

uint32_t SmallPicture(PPCContext& ctx, uint8_t* base, uint32_t package, const AddedForm& form, bool chart) {
    const uint32_t game = call(get_picture, ctx, base, {package, form.icon, kTexture}), own = game ? own_picture(base, form, package, form.icon, game, chart) : 0;
    return own ? own : loose_picture(base, package, form.icon, kTexture, game);
}

std::span<Hook* const> SmallPictureHooks() { return all; }
