#include "hooks.h"

#include "online.h"

#include <cmath>
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstring>
#include <ctime>
#include <map>
#include <mutex>
#include <regex>
#include <set>
#include <vector>

#include <rex/platform/thread.h>

#include "character_list.h"
#include "character_select.h"
#include "clip_camera.h"
#include "custom_sets.h"
#include "effect_packs.h"
#include "form_extras.h"
#include "giants.h"
#include "fps120.h"
#include "hook.h"
#include "model_extras.h"
#include "mods.h"
#include "moveset_events.h"
#include "pc_menu.h"
#include "photo_mode.h"
#include "second_looks.h"
#include "skinning.h"
#include "small_pictures.h"
#include "space_film.h"
#include "select_fighters.h"
#include "tag_team_parts.h"
#include "ultimate_items.h"
#include "unlock.h"
#include "../../PortNative/paths.h"
#include "../../PortNative/picture.h"
#include "auras.h"
#include "world_draw.h"
#include "world_effects.h"
#include <rex/kernel/heap.h>
#include <rex/kernel/thread_state.h>
#include <rex/logging/log_category.h>

// Added characters: the menus and the save file know only the base game's 100, so there an added one stands behind the
// character it starts from. In the strip of forms, up and down switch to it. Only the fight gets its own number.
namespace {

const rb2::modloader::AddedForm* added_form(uint32_t id) {
    const auto* added = GetAddedCharacters();
    return added ? added->form(id) : nullptr;
}

constexpr uint32_t kCharacterArchive = 1;

// The stage of a mod that was chosen on Map Select, for as long as the game stays in that mode. For the game it is the one it is based on.
struct {
    int number = -1;
    uint32_t mode = 0;
} own_stage;
uint32_t game_mode(const Memory& memory) { return memory.get(memory.get(0x8264C39C) + 4); }

}  // namespace
const rb2::modloader::Stage* CurrentStage(uint8_t* base) { return own_stage.number < 0 || own_stage.mode != game_mode(Memory{base}) ? nullptr : &GetStages()[size_t(own_stage.number)]; }
namespace {

// "battle\\map\\map03_i.pak", with "_2p" behind the number for a divided screen. Its effects and sounds stay those of the game's stage.
const std::filesystem::path* file_of_stage(const Memory& memory, const std::string& path) {
    static const std::regex pattern(R"(battle\\map\\map\d\d(?:_2p)?_([imv])\.pak)");
    std::smatch part;
    if (own_stage.number < 0 || own_stage.mode != game_mode(memory) || !std::regex_match(path, part, pattern)) return nullptr;
    const auto& stage = GetStages()[size_t(own_stage.number)];
    return part.str(1) == "m" ? &stage.scene : part.str(1) == "i" ? &stage.indices : &stage.vertices;
}

// Songs of mods have numbers behind the game's, and their files are "sound\\US\\bgm\\bgm_1NN_us.adx" to the game.
constexpr uint32_t kFirstOwnSong = 62, kFirstOwnMusic = 100;

const std::filesystem::path* file_of_song(std::string_view wanted) {
    constexpr std::string_view kName = "\\bgm\\bgm_";
    const size_t at = wanted.find(kName);
    if (at == std::string_view::npos) return nullptr;
    const uint32_t number = uint32_t(std::atoi(wanted.data() + at + kName.size())) - kFirstOwnMusic;
    return number < GetSongs().size() ? &GetSongs()[number] : nullptr;
}

// "battle\\character\\model\\chara_508_1p_model_m.pak" is a part of prop 108.
const std::filesystem::path* file_of_prop(const std::string& path) {
    static const std::regex pattern(R"(.*chara_([56]\d\d)_\dp_model_([miv])\.pak)");
    std::smatch part;
    if (GetProps().empty() || !std::regex_match(path, part, pattern)) return nullptr;
    const auto prop = GetProps().find(uint32_t(std::stoi(part.str(1))) - 400);
    return prop == GetProps().end() ? nullptr : &prop->second[std::string_view("miv").find(part.str(2))];
}

// The number of the archive and the file in it, by name.
extern Hook find_file;
void FindFile(PPCContext& __restrict ctx, uint8_t* base) {
    const auto* added = GetAddedCharacters();
    if (!added && GetStages().empty() && GetSongs().empty() && GetProps().empty()) return find_file.game(ctx, base);
    char* const path = reinterpret_cast<char*>(base + ctx.r5.u32);
    char* const minus = std::strstr(path, "_-");  // see LoadPicture
    if (minus) std::memmove(minus + 1, minus + 2, std::strlen(minus + 1));
    const Memory memory{base};
    const uint32_t archive = ctx.r3.u32, number = ctx.r4.u32;
    const auto use = [&](const std::filesystem::path& mod) {
        const auto* const place = mod.empty() ? nullptr : GetAddedFile(mod);
        if (place) memory.set(archive, kCharacterArchive), memory.set(number, place->number);
        return place != nullptr;
    };
    const std::string wanted = path;
    if (const auto* const stage = file_of_stage(memory, wanted); stage && use(*stage)) return;
    if (const auto* const song = file_of_song(wanted); song && use(*song)) return;
    if (const auto* const prop = file_of_prop(wanted); prop && use(*prop)) return;
    if (!added || (!minus && wanted.find("chara_up_chips_") != std::string::npos)) return find_file.game(ctx, base);
    const auto file = added->find(wanted);
    if (use(file.mod)) return;
    if (!file.game.empty()) std::memcpy(path, file.game.c_str(), file.game.size() + 1);  // never longer than it was
    find_file.game(ctx, base);
    if (!file.game.empty() && wanted.starts_with("sound")) use(added->find_voice(wanted, GetSoundName(memory.get(number))));
}
Hook find_file{0x823E0E30, FindFile};

// Where a file is, by its number: (archive, number, archive's name, ?, first sector, sectors, bytes), all but the first two to write to.
extern Hook place_of_file;
void PlaceOfFile(PPCContext& __restrict ctx, uint8_t* base) {
    const auto* const place = ctx.r3.u32 == kCharacterArchive ? GetAddedFile(ctx.r4.u32) : nullptr;
    const uint32_t sector = ctx.r7.u32, sectors = ctx.r8.u32, bytes = ctx.r9.u32;
    if (place) ctx.r4.u64 = 0;  // for what all files have in common
    place_of_file.game(ctx, base);
    if (!place || ctx.r3.s32 < 0) return;
    const Memory memory{base};
    const uint32_t archive = memory.get(0x82670960 + kCharacterArchive * 4);
    memory.set(sector, memory.get(archive + 276) + uint32_t(place->position / 2048));
    memory.set(sectors, uint32_t((place->size + 2047) / 2048));
    memory.set(bytes, uint32_t(place->size));
}
Hook place_of_file{0x82465BE0, PlaceOfFile};

// The game takes a file for one of the graphics card's if it lies between the ends of the heap for these. For files elsewhere the ends move apart. The
// heap itself needs the right ones: it finds its first and last block by them.
constexpr uint32_t kHeaps = 0x8264C554;  // main, small, and those for files of kinds 2 and 3
struct Ends { uint32_t heap, start, end; };
std::array<Ends, 2> right_ends{};

}  // namespace
void WidenHeap(const Memory& memory, uint32_t kind, uint32_t start, uint32_t size) {
    const uint32_t heap = memory.get(kHeaps + kind * 4), first = memory.get(heap + 12), last = memory.get(heap + 16);
    if (!right_ends[kind - 2].heap) right_ends[kind - 2] = {heap, first, last};
    memory.set(heap + 12, std::min(first, start)), memory.set(heap + 16, std::max(last, start + size));
}
namespace {
void with_right_ends(PPCContext& ctx, uint8_t* base, uint32_t heap, const Hook& function) {
    const auto ends = std::ranges::find(right_ends, heap, &Ends::heap);
    if (!heap || ends == right_ends.end()) return function.game(ctx, base);
    const Memory memory{base};
    const uint32_t first = memory.get(heap + 12), last = memory.get(heap + 16);
    memory.set(heap + 12, ends->start), memory.set(heap + 16, ends->end);
    function.game(ctx, base);
    memory.set(heap + 12, first), memory.set(heap + 16, last);
}
// Puts a free block into its heap's list: (heap, block)
extern Hook list_block;
void ListBlock(PPCContext& __restrict ctx, uint8_t* base) { with_right_ends(ctx, base, ctx.r3.u32, list_block); }
Hook list_block{0x823B8740, ListBlock};

// Makes a heap: (number, start, size, ...). The game leaves 54 MB of the console's memory alone and needs a third of them. For large stages the main
// heap gets a part of the rest, right in front of it.
extern Hook make_heap;
void MakeHeap(PPCContext& __restrict ctx, uint8_t* base) {
    constexpr uint32_t kMore = 24u << 20;  // leaves some for 120 FPS and the pictures of our own
    if (ctx.r3.u32 == 0 && std::ranges::any_of(GetStages(), &rb2::modloader::Stage::large)) {
        const bool done = rex::kernel::ThreadState::Get()->GetAddressSpace()->LookupHeapByType(true, 0x10000)->AllocFixed(ctx.r4.u32 - kMore, kMore, 0x10000,
            rex::kernel::kMemoryAllocationReserve | rex::kernel::kMemoryAllocationCommit, rex::kernel::kMemoryProtectRead | rex::kernel::kMemoryProtectWrite);
        if (done) ctx.r4.u64 = ctx.r4.u32 - kMore, ctx.r5.u64 = ctx.r5.u32 + kMore;
        else REXLOG_WARN("The main heap cannot grow: large stages may not fit");
    }
    make_heap.game(ctx, base);
}
Hook make_heap{0x823B97F8, MakeHeap};

// The console's time zone: (where to), the minutes to add for UTC first. The system says UTC for all, and the dates of saved replays were off by hours.
extern Hook time_zone;
void TimeZone(PPCContext& __restrict ctx, uint8_t* base) {
    const uint32_t zone = ctx.r3.u32;
    time_zone.game(ctx, base);
    const std::time_t now = std::time(nullptr);
    std::tm utc = *std::gmtime(&now);
    utc.tm_isdst = -1;
    Memory{base}.set(zone, uint32_t(int32_t(std::difftime(std::mktime(&utc), now) / 60)));
}
Hook time_zone{0x823F60C8, TimeZone};

// The disc has the texts in six languages, but this edition goes back to English at its start for all except French and Spanish. (the game's system object)
constexpr uint32_t kSystem = 0x8264C23C, kLanguage = 312, kLastLanguage = 6;
uint32_t language = kLastLanguage + 1;  // as the game numbers them: the one of the console
extern Hook read_language, start_up;
void ReadLanguage(PPCContext& __restrict ctx, uint8_t* base) {
    const uint32_t system = ctx.r3.u32;
    read_language.game(ctx, base);
    language = Memory{base}.get(system + kLanguage);
}
Hook read_language{0x823A80A0, ReadLanguage};
void StartUp(PPCContext& __restrict ctx, uint8_t* base) {
    start_up.game(ctx, base);
    const Memory memory{base};
    if (const uint32_t system = memory.get(kSystem); system && language <= kLastLanguage) memory.set(system + kLanguage, language);
}
Hook start_up{0x821002C8, StartUp};

// Threads of the game wait for each other by asking again and again: for the parts of a job, and the drawing thread for the graphics chip. Who asked
// five times in a row sleeps a moment instead, which halves the processor's work in a fight. The game gives the thread's time away between the questions,
// with true for "another thread had it". On Windows the shortest sleep is about half a millisecond, so only who has waited for a whole one sleeps there.
struct Patience {
#ifdef _WIN32
    static constexpr std::chrono::microseconds kFirst{1000}, kRest{500};
#else
    static constexpr std::chrono::microseconds kFirst{0}, kRest{50};
#endif
    std::chrono::steady_clock::time_point last, since;
    int times = 0;
    bool rest() {
        using namespace std::chrono_literals;
        const auto now = std::chrono::steady_clock::now();
        if (now - last < 150us) ++times;
        else times = 0, since = now;
        const bool long_enough = times > 3 && now - since >= kFirst;
        if (long_enough) rex::platform::SleepFor(kRest);
        last = std::chrono::steady_clock::now();
        return long_enough;
    }
};
extern Hook give_time, wait_for_chip;
void GiveTime(PPCContext& __restrict ctx, uint8_t* base) {
    static thread_local Patience patience;
    if (patience.rest()) ctx.r3.u64 = 1;
    else give_time.game(ctx, base);
}
Hook give_time{0x823F0458, GiveTime};
void WaitForChip(PPCContext& __restrict ctx, uint8_t* base) {
    static thread_local Patience patience;
    patience.rest();
    wait_for_chip.game(ctx, base);
}
Hook wait_for_chip{0x82497C48, WaitForChip};

// Asks the console for memory: (size, address, alignment, protection), and gives it back: (address). The pictures of a film come from there, and the game
// ends when it gets none. What it cannot have there it gets from its main heap, which has enough while a film plays.
extern Hook console_memory, console_memory_back, free_memory;
Hook take_memory{0x823B8908, nullptr};  // (heap, size, alignment, 0) gives the block
std::mutex instead_lock;
std::set<uint32_t> instead;
void ConsoleMemory(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t size = ctx.r3.u32, alignment = std::max(ctx.r5.u32, 4096u), heap = memory.get(kHeaps);
    console_memory.game(ctx, base);
    const uint32_t block = !ctx.r3.u32 && heap ? call(take_memory, ctx, base, {heap, size, alignment, 0}) : 0;
    if (!block) return;
    const uint32_t at = memory.get(block + 16);
    std::memset(base + at, 0, size);
    const std::lock_guard lock(instead_lock);
    instead.insert(at), ctx.r3.u64 = at;
}
void ConsoleMemoryBack(PPCContext& __restrict ctx, uint8_t* base) {
    const uint32_t at = ctx.r3.u32;
    {
        const std::lock_guard lock(instead_lock);
        if (!instead.erase(at)) return console_memory_back.game(ctx, base);
    }
    call(free_memory, ctx, base, {Memory{base}.get(kHeaps), Memory{base}.get(at - 4)});
}
Hook console_memory{0x823F2418, ConsoleMemory}, console_memory_back{0x823F2520, ConsoleMemoryBack};

// Gives a file (the object in r3) its memory. Many files have a fixed place, made for the size of the game's own file, and the
// game does not look whether they fit. A mod's bigger file gets memory of its own then, as files without a place do. All of it comes from the main
// heap: the two for the graphics card's files have to keep room for what the game loads later.
extern Hook make_room;
void MakeRoom(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t file = ctx.r3.u32, place = file + 48, room = memory.get(file + 52), at = memory.get(place);
    const uint32_t size = std::max(memory.get(file + 44), memory.get(file + 84) ? memory.get(file + 92) : 0);
    if (!at || !room || size <= room) return make_room.game(ctx, base);
    memory.set(place, 0);
    for (const uint32_t kind : {2u, 3u}) {
        // Files with a place do not say their kind: it is that of the heap around the place.
        const uint32_t heap = memory.get(kHeaps + kind * 4), start = right_ends[kind - 2].heap ? right_ends[kind - 2].start : memory.get(heap + 12);
        if (at < start || at - start >= memory.get(heap + 20)) continue;
        const uint32_t block = call(take_memory, ctx, base, {memory.get(kHeaps), size, 4096, 0});
        if (!block) {
            REXLOG_WARN("No memory for a file of {} bytes for the graphics card", size);
            break;
        }
        const uint32_t contents = memory.get(block + 16);
        for (const auto& [to, value] : {std::pair{48u, contents}, {52u, size}, {56u, 1u}, {68u, contents}}) memory.set(file + to, value);
        return WidenHeap(memory, kind, contents, size);
    }
    make_room.game(ctx, base);
}
Hook make_room{0x823BD978, MakeRoom};

// The strip of forms on the select screen.
struct Strip {
    static constexpr uint32_t kSelection = 48, kInput = 52, kPlayer = 56, kState = 60, kScreen = 20, kOpen = 92, kCursor = 96, kForms = 132;
};
Hook form_under_cursor{0x822B43B0, nullptr};
std::array<const rb2::modloader::AddedForm*, 2> chosen{}, shown{};  // by both players and for them: an added form, or null

std::string song_name(const Memory& memory, uint32_t at);
// Shows a character's name: (what in, character). Then all names are there, for Tag Team.
extern Hook show_name;
Hook name_texts{0x8237FA78, nullptr};
void ShowName(PPCContext& __restrict ctx, uint8_t* base) {
    show_name.game(ctx, base);
    if (TagTeam() < 2) return;
    const Memory memory{base};
    const uint32_t texts = call(name_texts, ctx, base, {}), characters = memory.get(memory.get(memory.get(0x8264C3EC) + 52) + 4);
    for (uint32_t character = 0; character < 100; ++character)
        if (const uint32_t text = memory.get(characters + character * 80 + 4); text != ~0u) NameFighter(character, song_name(memory, texts + memory.get(texts + text * 48 + 16)));
}
Hook show_name{0x82377DE8, ShowName};

// Shows a character of the base game, or if there is one the added form.
void show(PPCContext& ctx, uint8_t* base, uint32_t strip, uint32_t character, const rb2::modloader::AddedForm* form = nullptr) {
    const Memory memory{base};
    const uint32_t player = memory.get(strip + Strip::kPlayer);
    if (player < shown.size()) shown[player] = form;
    if (form) {
        std::vector<const rb2::modloader::AddedForm*> forms{form};
        for (const auto* const list : {&shown, &chosen})
            for (const auto* const other : *list)
                if (other) forms.push_back(other);
        SeatForMenu(base, forms);
        character = form->id;
    }
    const uint32_t names = memory.get(memory.get(memory.get(strip + Strip::kScreen) + 64) + 88);
    call(show_name, ctx, base, {names, form ? form->donor : character});
    if (form) {
        // The names are behind the first table of game_resident_param, see AddedCharacters.
        const uint32_t resident = memory.get(memory.get(0x8264C2D0) + 16);
        const uint32_t files = memory.get((memory.get(resident + 40) == 1 ? resident : memory.get(resident + 12)) + 104);
        const uint32_t tables = memory.get(files + 48) + memory.get(memory.get(files + 68) + 112);
        const uint32_t text = tables + memory.get(tables + 16) + uint32_t(rb2::modloader::AddedCharacters::kNamesAt + (form->id - rb2::modloader::AddedCharacters::kFirst) * 2 * rb2::modloader::AddedCharacters::kNameSize);
        memory.set(memory.get(names + 16) + 84, text);
        NameFighter(character, song_name(memory, text));
        memory.set(memory.get(names + 20) + 84, form->form_name.empty() ? 0 : text + uint32_t(rb2::modloader::AddedCharacters::kNameSize));
    }
    const uint32_t row = memory.get(strip + Strip::kSelection) + memory.get(strip + Strip::kPlayer) * 12;
    memory.set(row + 104, character);  // the picture to load
    memory.set(row + 112, 0);
}

// The big picture of a player on the select screen: takes the wanted character (at 4) as the one to load (at 8), if it is below 100.
extern Hook take_picture;
void TakePicture(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t picture = ctx.r3.u32, wanted = memory.get(picture + 4), current = memory.get(picture + 8);
    const auto* form = added_form(wanted);
    constexpr uint32_t kLoading = 2;
    if (form && wanted == current && memory.get(picture + 16) - 1 < kLoading) return memory.set(picture + 4, uint32_t(-1)), memory.set(picture + 20, uint32_t(-1));  // on its way
    if (!form || wanted == current) return take_picture.game(ctx, base);
    memory.set(picture + 4, form->donor);
    memory.set(picture + 8, uint32_t(-1));  // the character it starts from may be the current one, that is not enough here
    take_picture.game(ctx, base);
    const bool taken = memory.get(picture + 4) == uint32_t(-1);
    memory.set(picture + 8, taken ? wanted : current);
    if (!taken) memory.set(picture + 4, wanted);
}
Hook take_picture{0x82377890, TakePicture};

// What a player chose is a row of 20 bytes: flags, character, form... The game copies it whole, so the added form goes with it in
// a part of the flags that the game does not use.
constexpr uint32_t kAddedShift = 16, kAddedMask = 0x7Fu << kAddedShift;
// What these bits stand for; 0 is nobody. As long as every form has a number of its own, it is that one, also in a saved replay.
std::array<const rb2::modloader::AddedForm*, (kAddedMask >> kAddedShift) + 1>& in_rows() {
    static auto forms = [] {
        std::array<const rb2::modloader::AddedForm*, (kAddedMask >> kAddedShift) + 1> all{};
        for (uint32_t id = 0; id < all.size(); ++id) all[id] = added_form(id);
        return all;
    }();
    return forms;
}
uint32_t selection_rows(const Memory& memory) { return memory.get(0x8264C39C); }

uint32_t bits_for(const Memory& memory, const rb2::modloader::AddedForm* form) {
    if (!form) return 0;
    static size_t next = 0;
    auto& known = in_rows();
    size_t place = size_t(std::ranges::find(known, form) - known.begin());
    if (place == known.size()) {
        constexpr uint32_t kRows = 18;  // both teams, or 16 for a tournament, and two choices
        const auto taken = [&](size_t one) {
            for (uint32_t row = selection_rows(memory) + 16, end = row + kRows * 20; row < end; row += 20)
                if ((memory.get(row) & kAddedMask) >> kAddedShift == one) return true;
            return false;
        };
        do next = next + 1 == known.size() ? 1 : next + 1;
        while (taken(next));
        known[place = next] = form;
    }
    return uint32_t(place) << kAddedShift;
}

// The members of both teams get numbers in the game, the first ones first.
void seat_teams(uint8_t* base) {
    if (!GetAddedCharacters()) return;
    const Memory memory{base};
    std::vector<const rb2::modloader::AddedForm*> forms;
    std::vector<uint32_t> others;
    for (uint32_t member = 0; member < 5; ++member)
        for (const uint32_t side : {0, 1}) {
            const uint32_t row = selection_rows(memory) + 16 + (side * 5 + member) * 20, character = memory.get16(row + 4);
            const auto* const form = GetAddedChoice(base, row);
            if (form && form->donor == character) forms.push_back(form);
            else others.push_back(character);
        }
    SeatForFight(base, forms, others);
    for (const auto* const form : forms) NameFighter(form->id, form->name);
}

// The versus screen loads the same pictures as the select screen, but asks for the character that the added form is based on.
bool selection_done = false;

// Loads that picture: (loader, 0 for the left and 1 for the right side, or for teams 0..9 for the members, character...). From 100 up it would always be the left one, and
// the game has such files itself: 100 + a character is for Power Battle. So the number goes in as a negative one, and FindFile gets
// "chara_up_chips_r_-101_m.pak".
extern Hook load_picture;
void LoadPicture(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const bool teams = memory.get(ctx.r3.u32 + 44);
    if (selection_done && TournamentFighter(base, 0) && ctx.r4.u32 < 2) {
        std::vector<const rb2::modloader::AddedForm*> forms;
        for (uint32_t member = 0; member < 10; ++member)
            if (const auto* const form = GetAddedFighter(base, TournamentFighter(base, member))) forms.push_back(form);
        if (!forms.empty()) SeatForFight(base, forms, {});
        for (uint32_t member = ctx.r4.u32 * 5, end = member + 5; member < end; ++member)
            if (const auto* const form = GetAddedFighter(base, TournamentFighter(base, member)); form && form->donor == ctx.r5.u32) {
                ctx.r5.u64 = form->id;
                break;
            }
    } else if (selection_done && ctx.r4.u32 < (teams ? 10 : 2)) {
        seat_teams(base);
        for (uint32_t row = selection_rows(memory) + 16 + ctx.r4.u32 * (teams ? 20 : 100), end = row + (teams ? 20 : 100); row < end; row += 20)
            if (const auto* form = GetAddedChoice(base, row); form && form->donor == ctx.r5.u32 && memory.get16(row + 4) == form->donor) {
                ctx.r5.u64 = form->id;
                break;
            }
    }
    if (added_form(ctx.r5.u32)) ctx.r5.s64 = -int64_t(ctx.r5.u32);
    load_picture.game(ctx, base);
}
Hook load_picture{0x82381180, LoadPicture};

// The forms of a character on the select screen, for the grid and the strip: a record with their number at 8 and the forms from 16 on.
// With only one the strip does not open, so a character that has an added form gets an empty second one.
extern Hook find_forms;
void FindForms(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t character = ctx.r4.u32;
    if (const uint32_t one = OneForm(base, character)) return void(ctx.r3.u64 = one);
    find_forms.game(ctx, base);
    const uint32_t record = ctx.r3.u32;
    const auto* added = GetAddedCharacters();
    if (!added || !record || memory.get(record + 8) != 1 || std::ranges::find(added->forms(), character, &rb2::modloader::AddedForm::donor) == added->forms().end()) return;
    memory.set(record + 20, uint32_t(-1));
    memory.set(record + 8, 2);
}
Hook find_forms{0x822AB008, FindForms};

// The strip opens and takes that record. The empty form is not for it.
extern Hook strip_open;
void StripOpen(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t strip = ctx.r3.u32;
    strip_open.game(ctx, base);
    if (memory.get(strip + Strip::kForms) == 2 && memory.get(strip + Strip::kForms + 8) == uint32_t(-1)) memory.set(strip + Strip::kForms, 1);
}
Hook strip_open{0x822B3B30, StripOpen};

// Some fights only allow a group of characters. The game asks that for the character an added form is based on; the mod can say more.
bool allowed(const Memory& memory, const rb2::modloader::AddedForm& form) {
    const uint32_t rows = selection_rows(memory), rule = memory.get(rows + 392);
    const auto* const own = GetAddedCharacters()->extras(form);
    return !own || !(memory.get(rows) & 0x4000) || rule > 10 || own->rules >> rule & 1;
}

extern Hook strip_update;
void StripUpdate(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t strip = ctx.r3.u32, player = memory.get(strip + Strip::kPlayer);
    selection_done = false;
    const auto* added = GetAddedCharacters();
    if (added && player < chosen.size() && memory.get(strip + Strip::kState) == 1 && memory.get(strip + Strip::kOpen)) {
        const uint32_t input = memory.get(strip + Strip::kInput), buttons = memory.get(input + 16);
        const bool up = buttons & 0x1001, down = buttons & 0x2002, other = memory.get(input + 20) || memory.get(input + 24);
        const int32_t character = int32_t(call(form_under_cursor, ctx, base, {strip}));
        if (memory.get(input + 24) && chosen[player] && character >= 0) chosen[player] = nullptr, show(ctx, base, strip, uint32_t(character));  // back to the grid
        if (up != down && !other && character >= 0) {
            std::vector<const rb2::modloader::AddedForm*> choices{nullptr};  // the first is the game's own
            for (const auto& form : added->forms())
                if (form.donor == uint32_t(character) && allowed(memory, form)) choices.push_back(&form);
            if (choices.size() > 1) {
                const size_t now = chosen[player] ? size_t(std::ranges::find(choices, chosen[player]) - choices.begin()) % choices.size() : 0;
                const size_t next = (now + (down ? 1 : choices.size() - 1)) % choices.size();
                chosen[player] = choices[next];
                show(ctx, base, strip, uint32_t(character), choices[next]);
                call(move_sound, ctx, base, {strip});
                return;
            }
        }
    }
    strip_update.game(ctx, base);
}
Hook strip_update{0x822B36C8, StripUpdate};

// Another form, or the strip opens.
extern Hook strip_move;
void StripMove(PPCContext& __restrict ctx, uint8_t* base) {
    if (const uint32_t player = Memory{base}.get(ctx.r3.u32 + Strip::kPlayer); player < chosen.size()) chosen[player] = nullptr;
    strip_move.game(ctx, base);
}
Hook strip_move{0x822B41E8, StripMove};

extern Hook strip_confirm;
void StripConfirm(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t player = memory.get(ctx.r3.u32 + Strip::kPlayer), row = selection_rows(memory) + 336 + player * 20;
    if (player < chosen.size()) memory.set(row, (memory.get(row) & ~kAddedMask) | bits_for(memory, chosen[player]));
    strip_confirm.game(ctx, base);
}
Hook strip_confirm{0x822B3F98, StripConfirm};

// Makes the record of a fighter from such a row: (side, member, side of the row, member of the row).
extern Hook enter_fight;
void EnterFight(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t row = selection_rows(memory) + 16 + (ctx.r5.u32 * 5 + ctx.r6.u32) * 20;
    const uint32_t flags = memory.get(row);
    const uint16_t character = memory.get16(row + 4), form = memory.get16(row + 6);
    const auto* added = GetAddedChoice(base, row);
    // The rows of a tournament are not teams, see MakeFighters.
    if (!memory.get(0x8264C3B8)) seat_teams(base);
    else if (added) SeatForFight(base, {&added, 1}, {});
    if (!added || added->donor != character) return enter_fight.game(ctx, base);
    memory.set(row, flags & ~kAddedMask);
    memory.set16(row + 4, uint16_t(added->id));
    if (flags & 8) memory.set16(row + 6, uint16_t(added->id));
    enter_fight.game(ctx, base);
    memory.set(row, flags);
    memory.set16(row + 4, character);
    memory.set16(row + 6, form);
}
Hook enter_fight{0x822C3848, EnterFight};

uint32_t of_side(const Memory& memory, uint32_t first, uint32_t side) { return memory.get(memory.get(memory.get(0x8264C31C) + 60) + first + side * 4); }

// The list of what a fighter can turn into. The game leaves out all numbers from 100 up, so they are filled in behind it.
// Whether a form is unlocked is not asked: the save file does not know them.
Hook next_form{0x82193C78, nullptr}, next_fusion{0x82193D80, nullptr}, form_record{0x82193988, nullptr}, loaded_record{0x821937E0, nullptr}, same_record{0x821938A0, nullptr},
    find_display{0x82193788, nullptr}, is_forbidden{0x821FD518, nullptr};
struct FormMenu {
    static constexpr uint32_t kSide = 0, kTeam = 92, kForms = 108, kFusions = 124, kMates = 140, kMateOf = 156, kHasFusion = 208, kLoaded = 224;
};
extern Hook form_menu;
void FormMenuBuilt(PPCContext& __restrict ctx, uint8_t* base) {
    const uint32_t menu = ctx.r3.u32;
    form_menu.game(ctx, base);
    if (!GetAddedCharacters()) return;
    const Memory memory{base};
    const uint32_t side = memory.get(menu + FormMenu::kSide), fight = memory.get(memory.get(0x8264C31C) + 60);
    const uint32_t fighter = memory.get(fight + (side + 4639) * 4), character = memory.get(fighter + 36);
    const uint32_t member = fight + 18724 + side * 47196 + memory.get(fighter + 28) * 9436;
    const uint32_t row = memory.get(fight) + memory.get(memory.get(fight) + 544) + character * 33;
    PPCContext own = ctx;
    const uint32_t record = own.r1.u32 - 512;  // room for one on the game's stack
    own.r1.u64 = record - 512;
    const uint32_t display = call(find_display, own, base, {}), icons = display ? memory.get(display + (side + 17) * 4) : 0;
    const bool shown = icons && !call(is_forbidden, own, base, {side, 374});
    if (icons && !call(is_forbidden, own, base, {side, 375}))
        for (uint32_t slot = 0; slot < 4; ++slot) {  // the page of the team
            const auto* const added = added_form(memory.get(menu + FormMenu::kTeam + slot * 4));
            if (!added) continue;
            memory.set(icons + 7456 + slot * 4, PictureNumber(*added));
            memory.set(display + 184 + side * 48 + slot * 4, added->icon);
        }
    for (uint32_t slot = 0; slot < 4; ++slot) {
        const uint32_t form = call(next_form, own, base, {member, slot});
        const auto* const added = added_form(form);
        if (!added) continue;
        memory.set(menu + FormMenu::kForms + slot * 4, form);
        if (shown) {  // what 82209A00 does for the others
            memory.set(icons + 7472 + slot * 4, PictureNumber(*added));
            memory.set(icons + 7448, uint32_t(-1));
            memory.set(icons + 7596, 0);
            memory.set(display + 184 + side * 48 + 16 + slot * 4, added->icon);
        }
        if (base[row + 11 + slot] & 4) continue;
        PPCContext with_flag = own;
        with_flag.r7.u64 = 1;
        call(form_record, with_flag, base, {side, record, member, form});
        if (call(same_record, own, base, {call(loaded_record, own, base, {side}), record})) memory.set(menu + FormMenu::kLoaded, slot);
    }
    // The page of fusions: into whom, and with which member of the team. The game knows the partner by the first number in its row, that of its family.
    for (uint32_t slot = 0; slot < 4; ++slot) {
        const uint32_t into = call(next_fusion, own, base, {member, slot});
        const auto* const added = added_form(into);
        if (!added) continue;
        for (uint32_t i = 0; i < 4; ++i) {
            const uint32_t place = memory.get(menu + FormMenu::kMates + i * 4), mate = fight + 18724 + side * 47196 + place * 9436;
            if (place > 4 || base[mate + 61] & 0x20 || base[row - character * 33 + memory.get(mate) * 33] != base[row + 19]) continue;
            memory.set(menu + FormMenu::kFusions + slot * 4, into);
            memory.set(menu + FormMenu::kMateOf + slot * 4, place);
            memory.set(menu + FormMenu::kHasFusion, 1);
            if (shown) {
                memory.set(icons + 7488 + slot * 4, PictureNumber(*added));
                memory.set(display + 184 + side * 48 + 32 + slot * 4, added->icon);
            }
            break;
        }
    }
}
Hook form_menu{0x821AF5F0, FormMenuBuilt};

// Gives the attack bar and the Skill List the fighter (24 in r3) and its attacks. Their names are known by the base game's characters.
extern Hook attack_names;
void AttackNames(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    if (KeepNames(memory, ctx.r3.u32, ctx.r4.u32)) return;
    const uint32_t at = ctx.r3.u32 + 24;
    const auto* const form = added_form(memory.get(at));
    if (form) memory.set(at, form->attacks);
    attack_names.game(ctx, base);
    if (form) memory.set(at, form->id);
}
Hook attack_names{0x8226B928, AttackNames};

// Puts the numbers of the texts with five attacks' names into the attack bar: (screen, side, character and attack numbers in r5 to r7).
extern Hook attack_bar;
void AttackBar(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t screen = ctx.r3.u32, side = ctx.r4.u32;
    const uint32_t attacks[] = {ctx.r5.u32, uint32_t(ctx.r6.u64 >> 32), ctx.r6.u32, uint32_t(ctx.r7.u64 >> 32), ctx.r7.u32};
    attack_bar.game(ctx, base);
    const auto* const characters = GetAddedCharacters();
    if (!characters || side > 1) return;
    const uint32_t character = memory.get(of_side(memory, 18556, side) + 36);
    for (uint32_t i = 0; i < 5; ++i)
        if (const uint32_t name = characters->attack_name(character, attacks[i]))
            for (const uint32_t at : {memory.get(screen + 52 + side * 4) + 18792, memory.get(screen + 112) + 4220}) memory.set(at + i * 4, name);
}
Hook attack_bar{0x82209438, AttackBar};

// The page Skill List: (page). Its table has the numbers of name and description for 14 attacks of each character.
extern Hook skill_list;
void SkillList(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t page = ctx.r3.u32, side = memory.get(page + 68);
    const auto* const characters = GetAddedCharacters();
    std::vector<std::pair<uint32_t, uint32_t>> changed;
    if (characters && side < 2) {
        const uint32_t row = memory.get(page + 112) + side * 28, table = memory.get(memory.get(page + 40) + 128);
        const uint32_t character = memory.get(of_side(memory, 18556, side) + 36);
        const auto* const own = characters->extras(character);
        for (uint32_t i = 1; i < 6; ++i) {
            const uint32_t attack = memory.get(row + i * 4), name = characters->attack_name(character, attack);
            if (attack >= 14) continue;
            const uint32_t at = table + (memory.get(row) * 14 + attack + 4) * 4, was = memory.get(at);
            uint32_t texts = own && own->move_list != decltype(own->move_list){} ? own->move_list[attack] : was;
            if (name) texts = name << 16 | (texts & 0xFFFF);
            if (texts != was) changed.emplace_back(at, was), memory.set(at, texts);
        }
    }
    skill_list.game(ctx, base);
    for (const auto& [at, was] : changed) memory.set(at, was);
}
Hook skill_list{0x8222AE90, SkillList};

// The course of a rush attack: (attack) with its side in +24. The table knows the base game's characters only, and the game reads on
// through nothing when an added one is not in it.
extern Hook find_rush;
void FindRush(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t attack = ctx.r3.u32, side = memory.get(attack + 24);
    const uint32_t at = side < 2 && GetAddedCharacters() ? of_side(memory, 18556, side) + 36 : 0;
    const auto* const form = at ? added_form(memory.get(at)) : nullptr;
    if (!form) return find_rush.game(ctx, base);
    uint32_t row = 0;
    const auto* const own = GetAddedCharacters()->extras(form->id);
    for (const uint32_t character : {own ? own->rush_source.value_or(form->attacks) : form->attacks, form->attacks, form->donor})
        if (!row) memory.set(at, character), row = call(find_rush, ctx, base, {attack});
    memory.set(at, form->id);
    static uint32_t nothing = 0;  // a course without steps
    if (!row && !nothing) {
        nothing = rex::kernel::ThreadState::Get()->GetAddressSpace()->SystemHeapAlloc(100, 4);
        for (uint32_t i = 0; i < 100; i += 4) memory.set(nothing + i, i % 12 == 8 ? 0xFFFF0000 : 0);
    }
    ctx.r3.u64 = row ? row : nothing;
}
Hook find_rush{0x821CD600, FindRush};

// After a fight: marks in the save file who took part. That has room for the base game's characters only, and would write behind them.
extern Hook remember_fighters;
void RememberFighters(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    std::vector<std::pair<uint32_t, uint32_t>> changed;
    for (uint32_t side = 0; side < 2; ++side) {
        const uint32_t team = memory.get(ctx.r3.u32 + 56) + 688 + side * 3048;
        for (uint32_t member = 0; member < std::min(memory.get(team + 764), 5u); ++member) {
            const uint32_t at = team + 8 + member * 152;
            if (const auto* form = added_form(memory.get(at))) changed.emplace_back(at, form->id), memory.set(at, form->donor);
        }
    }
    remember_fighters.game(ctx, base);
    for (const auto& [at, id] : changed) memory.set(at, id);
}
Hook remember_fighters{0x82234A28, RememberFighters};

// Reads a controller, once for each of the four in every frame: (user, state) gives 0 if there is one.
uint32_t frame = 0, last_fight_frame = 0;
extern Hook read_pad;
void ReadPad(PPCContext& __restrict ctx, uint8_t* base) {
    const uint32_t user = ctx.r3.u32, state = ctx.r4.u32;
    read_pad.game(ctx, base);
    if (user == 0) ++frame;
    EditPad(user, ctx.r3.u32 ? nullptr : base + state, last_fight_frame && frame - last_fight_frame <= 2);
}
Hook read_pad{0x8248EBD0, ReadPad};

Hook change_state{0x821B0790, nullptr};  // (fighter, action, 0)

// Moves the fighters. The game calls it during a pause too, where it does nothing.
extern Hook move_fighters;
void MoveFighters(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    constexpr uint32_t kPaused = 1;
    const bool runs = !(memory.get(memory.get(0x8264C320) + 44) & kPaused);
    if (runs) last_fight_frame = frame;
    // A team member who comes in falls until there is ground. Who never finds any stands after three seconds.
    static struct { uint32_t fighter, frames; } falls[2]{};
    const uint32_t fight = memory.get(memory.get(0x8264C31C) + 60);
    for (uint32_t side = 0; runs && fight && side < 2; ++side) {
        const uint32_t fighter = memory.get(fight + 18556 + side * 4);
        constexpr uint32_t kComesIn = 159, kFalls = 2;
        const bool falling = fighter && memory.get(fighter + 2960) == kComesIn && memory.get(fighter + 2492) == kFalls;
        if (!falling || falls[side].fighter != fighter) falls[side] = {fighter, 0};
        if (!falling || ++falls[side].frames < 180) continue;
        base[fighter + 5212] = uint8_t((base[fighter + 5212] & ~1) | (memory.get(fighter + 6624) != 0));
        call(change_state, ctx, base, {fighter, 0, 0});
        falls[side] = {};
    }
    move_fighters.game(ctx, base);
}
Hook move_fighters{0x82251AD8, MoveFighters};

// Super Rise Assist: Ascend and Descend, pressed at about the same time in any order, start a Super Rise. The game itself wants Descend
// just before Ascend, and only from standing. Not online, and not for the computer or a replay.
struct Input {  // what one side presses
    static constexpr uint32_t kSide = 716, kSource = 724, kHeld = 756, kPressed = 764, kAscendFrames = 792, kDescendFrames = 796, kCommands = 1500, kSeen = 2140;
    static constexpr uint32_t kBoth = 0x60, kSuperRise = 0x10;
};
struct { uint64_t frame; bool done; } rise[2];

bool can_rise(const Memory& memory, uint32_t input) {
    const uint32_t mode = battle_mode(memory);
    return SuperRiseAssist() && mode != 7 && mode != 8 && memory.get(input + Input::kSource) == 1 && memory.get(input + Input::kSide) < 2;
}

// Turns the buttons of a side into commands: (input).
extern Hook find_commands;
void FindCommands(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t input = ctx.r3.u32;
    find_commands.game(ctx, base);
    if (!can_rise(memory, input)) return;
    const uint32_t side = memory.get(input + Input::kSide);
    auto& now = rise[side];
    const uint64_t frame = uint64_t(memory.get(0x8264C358)) << 32 | memory.get(0x8264C35C);
    if (frame < now.frame) now.done = false;  // a new round
    now.frame = frame;
    if ((memory.get(input + Input::kHeld) & Input::kBoth) != Input::kBoth) return void(now.done = false);
    constexpr uint32_t kVanish = 48;
    if (memory.get(of_side(memory, 18524, side) + 2960) == kVanish) now.done = true;
    if (now.done) return;
    const uint32_t up = memory.get(input + Input::kAscendFrames), down = memory.get(input + Input::kDescendFrames);
    const bool close = up - 1 < 14 && down - 1 < 14 && std::max(up, down) - std::min(up, down) < 13;
    if (close || (memory.get(input + Input::kPressed) & Input::kBoth) == Input::kBoth) memory.set(input + Input::kCommands, memory.get(input + Input::kCommands) | Input::kSuperRise);
    else now.done = true;  // too far apart: let go first
}
Hook find_commands{0x821AC170, FindCommands};

// Sends a message to a fighter's state: (fighter, state, message). Standing knows the command itself, these states do not.
extern Hook state_message;
void StateMessage(PPCContext& __restrict ctx, uint8_t* base) {
    const Duel duel(Memory{base}, ctx.r3.u32);
    const uint32_t fighter = ctx.r3.u32, state = ctx.r4.u32;
    constexpr uint32_t kLook = 6, kRun = 2, kBrake = 4, kUpDown = 9, kJump = 16, kSuperRise = 27;
    if (ctx.r5.u32 == kLook && (state == kRun || state == kBrake || state == kUpDown || state == kJump) && SuperRiseAssist()) {
        const Memory memory{base};
        const uint32_t side = memory.get(fighter + 24), input = side < 2 ? of_side(memory, 18588, side) : 0;
        if (input && can_rise(memory, input) && (memory.get(input + Input::kCommands) & Input::kSuperRise) && (memory.get(input + Input::kHeld) & Input::kBoth) == Input::kBoth &&
            !(state == kUpDown && memory.get(fighter + 2492) == 2)) {
            memory.set(input + Input::kSeen, memory.get(input + Input::kSeen) | Input::kSuperRise);
            memory.set(input + Input::kCommands, memory.get(input + Input::kCommands) & ~Input::kSuperRise);
            rise[side].done = true;
            call(change_state, ctx, base, {fighter, kSuperRise, 0});
            return;
        }
    }
    state_message.game(ctx, base);
}
Hook state_message{0x821B07E8, StateMessage};

// Takes memory: (size). When the heap for small things is full, as with large mods, the main one has room. The game gives back only what carries
// the small heap's name, so such a block gets that name and a mark, and goes back to the main heap when it is freed.
// A block: its heap, in use (0 or 1), size, wanted size, where the contents begin.
constexpr uint32_t kMainHeap = kHeaps, kSmallHeap = kHeaps + 4, kFromMain = 2, kOwn = 3;
extern Hook take_small, free_memory;
void TakeSmall(PPCContext& __restrict ctx, uint8_t* base) {
    const uint32_t size = ctx.r3.u32;
    if (const uint32_t at = CrowdMemory(ctx, base, size)) return void(ctx.r3.u64 = at);
    take_small.game(ctx, base);
    if (ctx.r3.u32 || !size) return;
    const Memory memory{base};
    const uint32_t block = call(take_memory, ctx, base, {memory.get(kMainHeap), size, 16, 0});
    if (block) memory.set(block, memory.get(kSmallHeap)), memory.set(block + 4, kFromMain);
    ctx.r3.u64 = block ? memory.get(block + 16) : 0;
}
Hook take_small{0x823B85E0, TakeSmall};

// (heap, block)
void FreeMemory(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t block = ctx.r4.u32, use = block ? memory.get(block + 4) : 0;
    if (use == kFromCrowd) return;
    if (use == kOwn) return memory.set(block + 4, 0);
    if (use == kFromMain) {
        ctx.r3.u64 = memory.get(kMainHeap);
        memory.set(block, ctx.r3.u32), memory.set(block + 4, 1);
    }
    with_right_ends(ctx, base, block ? memory.get(block) : 0, free_memory);
}
Hook free_memory{0x823B8BE8, FreeMemory};

// Makes the lists of effects: (their owner). With large attacks of mods they are full too soon and parts are missing, so they get four times the room, outside
// of the game's memory. New records are all the same but for their number.
extern Hook make_effects;
void MakeEffects(PPCContext& __restrict ctx, uint8_t* base) {
    struct List { uint32_t owner_at, count, size, number_at, first; };
    constexpr List kLists[] = {{4, 256, 2464, 2196, 4}, {16, 512, 688, 28, 16}, {28, 1024, 1968, 168, 16}};
    constexpr uint32_t kTimes = 4, kHead = 32;
    static uint32_t rooms[std::size(kLists)];
    const Memory memory{base};
    const uint32_t owner = ctx.r3.u32;
    make_effects.game(ctx, base);
    for (size_t i = 0; i < std::size(kLists); ++i) {
        const auto& [owner_at, count, size, number_at, first] = kLists[i];
        const uint32_t old = memory.get(owner + owner_at), many = count * kTimes;
        if (!old || memory.get(owner + owner_at + 4) != count) continue;
        uint32_t& room = rooms[i];
        if (!room) {
            room = rex::kernel::ThreadState::Get()->GetAddressSpace()->SystemHeapAlloc(kHead + first + many * size, 16);
            if (!room) continue;
            memory.set(room + 4, 0);
        }
        if (memory.get(room + 4)) continue;  // another owner still has it
        const uint32_t contents = room + kHead, records = contents + first;
        memory.set(room, memory.get(kSmallHeap)), memory.set(room + 4, kOwn), memory.set(room + 16, contents), memory.set(contents - 4, room), memory.set(contents, many);
        for (uint32_t n = 0; n < many; ++n) std::memcpy(base + records + n * size, base + old, size), memory.set(records + n * size + number_at, n);
        memory.set(owner + owner_at, records), memory.set(owner + owner_at + 4, many);
        PPCContext own = ctx;
        own.r3.u64 = memory.get(kSmallHeap), own.r4.u64 = memory.get(old - first - 4);
        FreeMemory(own, base);  // not the game's own: the old list may come from the main heap
    }
    ctx.r3.u64 = owner;
}
Hook make_effects{0x823A9000, MakeEffects};

// Draws a layer of a menu: (layer). A picture that is not there, as in packages of mods with parts missing, ended the game.
extern Hook draw_layer;
void DrawLayer(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t layer = ctx.r3.u32, pictures = memory.get(layer + 176), list = memory.get(memory.get(memory.get(memory.get(pictures + 4) + 28) + 12) + memory.get16(layer + 180) * 4);
    const uint32_t count = memory.get16(memory.get(list + 4) + 10), parts = memory.get(list + 12);
    for (uint32_t i = 0; i < count; ++i) {
        const auto number = int32_t(memory.get(memory.get(parts + i * 4)));
        const uint32_t picture = number < 0 ? 0 : memory.get(memory.get(pictures + 8) + number * 4);
        if (picture && !memory.get(picture + 52)) return;
    }
    draw_layer.game(ctx, base);
}
Hook draw_layer{0x8216CDF8, DrawLayer};

// Close shots of attacks and intros cut into fighters: what is nearer than the near plane is not drawn. While a clip moves the camera, it is four times nearer.
extern Hook clip_camera, projection;
std::atomic<int64_t> clip_camera_at;
int64_t milliseconds() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

void ClipCamera(PPCContext& __restrict ctx, uint8_t* base) {  // writes the angle of view if the clip has one
    const Memory memory{base};
    constexpr uint32_t kNone = 0xF7FF7F7F;
    const uint32_t view = ctx.r3.u32 + 180, before = memory.get(view);
    memory.set(view, kNone);
    clip_camera.game(ctx, base);
    if (memory.get(view) == kNone) memory.set(view, before);
    else clip_camera_at = milliseconds();
}
Hook clip_camera{0x821A04B0, ClipCamera};

void Projection(PPCContext& __restrict ctx, uint8_t* base) {  // (matrix; angle, two scales, near, far)
    if (milliseconds() - clip_camera_at < 100) ctx.f4.f64 *= 0.25;
    projection.game(ctx, base);
}
Hook projection{0x823B9318, Projection};

// How a material is drawn: (state before, ?, material) gives another state, or 0 to keep it. Mods call a material "...twosided" when its
// back is to be seen too, such as a cape or hair.
extern Hook material_state;
void MaterialState(PPCContext& __restrict ctx, uint8_t* base) {
    const uint32_t before = ctx.r4.u32, material = ctx.r6.u32;
    material_state.game(ctx, base);
    const Memory memory{base};
    const uint32_t name = material ? memory.get(material + 16) : 0;
    if (!name) return;
    constexpr std::string_view kEnd = "twosided";
    const std::string_view text(reinterpret_cast<const char*>(base + name), strnlen(reinterpret_cast<const char*>(base + name), 128));
    if (text.size() < kEnd.size() || !std::ranges::equal(text.substr(text.size() - kEnd.size()), kEnd, {}, [](char c) { return char(c | 0x20); })) return;
    const uint32_t device = memory.get(0x8264C9D0);
    uint32_t state = ctx.r3.u32;
    if (!state) {  // room for one, as the function itself takes it
        const uint32_t room = memory.get(device + 20);
        state = memory.get(room + 16);
        memory.set(room + 44, 0), memory.set(room + 20, state), memory.set(room + 16, (state + 28 + 15) & ~15u);
        std::memmove(base + state, base + before, 28);
    }
    constexpr uint32_t kHiddenSide = 0x30000000;
    if (memory.get(state + 4) & kHiddenSide) {
        memory.set(state + 4, memory.get(state + 4) & ~kHiddenSide);
        if (state == device + 0x734) memory.set(device + 0x694, memory.get(device + 0x694) | 0x1000);  // it is in use: send it again
    }
    ctx.r3.u64 = state;
}
Hook material_state{0x823C7F60, MaterialState};

// Runs a function of the game with other values in some places of its memory.
void with_values(const Hook& hook, PPCContext& ctx, uint8_t* base, const std::vector<std::pair<uint32_t, uint32_t>>& values) {
    const Memory memory{base};
    std::vector<std::pair<uint32_t, uint32_t>> before;
    for (const auto& [at, value] : values) before.emplace_back(at, memory.get(at)), memory.set(at, value);
    hook.game(ctx, base);
    for (const auto& [at, value] : before) memory.set(at, value);
}

// The game writes the corners of effects into three blocks of memory in turn: (ring of blocks). The graphics card gets them two pictures
// later, and Direct3D waits for it only until the picture before the last is done. When it is that late, the game writes into a block
// that is still being read: for a moment effects spread over the whole screen. A fourth block takes its turn with the three.
extern Hook next_block;
void NextBlock(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t ring = ctx.r3.u32;
    next_block.game(ctx, base);
    if (ring != memory.get(memory.get(0x8264C9D0) + 20)) return;  // the other ring is for a thread that comes later
    static std::array<uint32_t, 4> blocks;
    static uint32_t turn = 0, of = 0;
    if (of != ring) {
        of = ring;
        for (uint32_t i = 0; i < 3; ++i) blocks[i] = memory.get(ring + 4 + i * 4);
        blocks[3] = blocks[0] && blocks[1] && blocks[2] ? call(console_memory, ctx, base, {memory.get(ring + 28), ~0u, 0x10000, 0x20000004}) : 0;  // the game's kind of memory for the card
        if (!blocks[3]) REXLOG_WARN("No memory for a fourth block of corners");
        turn = memory.get(ring + 24);
    }
    if (!blocks[3]) return;
    turn = (turn + 1) % 4;
    memory.set(ring + 4 + memory.get(ring + 24) * 4, blocks[turn]);
    memory.set(ring + 16, blocks[turn]), memory.set(ring + 20, blocks[turn]);
}
Hook next_block{0x823BB668, NextBlock};

// The game draws 1280 x 720. Three quarters of it is less work for a weak graphics card, and 1080p when everything is drawn twice as large.
// Steps of 16 keep the picture whole in the console's own graphics memory.
bool draws_less() {
    static const bool less = ThreeQuarters();  // the whole run: the pictures are made at the start
    return less;
}
uint32_t picture_width() { return draws_less() ? 960 : 1280; }
uint32_t picture_height() { return draws_less() ? 544 : 720; }
void make_smaller(PPCRegister& width, PPCRegister& height) {
    if (width.u32 == 1280 && height.u32 == 720) width.u64 = picture_width(), height.u64 = picture_height();
}
// Starts Direct3D: (.., .., .., .., what the picture is like, where the device goes). The size is in the renderer (+24, +28) too, 108 before that.
extern Hook start_direct3d, new_target, new_picture;
void StartDirect3D(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    if (const uint32_t like = ctx.r7.u32; like && draws_less() && memory.get(like) == 1280)
        for (const uint32_t at : {like, like - 84}) memory.set(at, picture_width()), memory.set(at + 4, picture_height());
    start_direct3d.game(ctx, base);
}
void NewTarget(PPCContext& __restrict ctx, uint8_t* base) { make_smaller(ctx.r4, ctx.r5), new_target.game(ctx, base); }
void NewPicture(PPCContext& __restrict ctx, uint8_t* base) { make_smaller(ctx.r5, ctx.r6), new_picture.game(ctx, base); }
Hook start_direct3d{0x82498310, StartDirect3D}, new_target{0x823D2140, NewTarget}, new_picture{0x823D22F8, NewPicture};

// Draws the glow of bright light: (bloom, ...). Its strength counts in two passes, so 0.4 leaves about a sixth of it.
extern Hook draw_bloom;
void DrawBloom(PPCContext& __restrict ctx, uint8_t* base) {
    if (!SoftBloom()) return draw_bloom.game(ctx, base);
    const uint32_t strength = ctx.r3.u32 + 64;
    with_values(draw_bloom, ctx, base, {{strength, std::bit_cast<uint32_t>(std::bit_cast<float>(Memory{base}.get(strength)) * .4f)}});
}
Hook draw_bloom{0x823DD498, DrawBloom};

// Effects are drawn on a picture of half the size and laid over the scene: (passes, ...). Both ways the game blurs and shifts it, which
// shows as an outline around the fighters. +64 is the size of the blur, +68 the shift.
extern Hook shrink_scene, lay_over_scene;
void ShrinkScene(PPCContext& __restrict ctx, uint8_t* base) {
    SharperImage() ? with_values(shrink_scene, ctx, base, {{ctx.r3.u32 + 64, 0}, {ctx.r3.u32 + 68, 0}}) : shrink_scene.game(ctx, base);
}
void LayOverScene(PPCContext& __restrict ctx, uint8_t* base) {
    SharperImage() ? with_values(lay_over_scene, ctx, base, {{ctx.r3.u32 + 64, 0}, {ctx.r3.u32 + 68, 0}}) : lay_over_scene.game(ctx, base);
}
Hook shrink_scene{0x8224D6B8, ShrinkScene}, lay_over_scene{0x8224DAB8, LayOverScene};

// Draws something: (what). The console puts the centre of a pixel half a pixel off, so a copy of the whole picture mixes neighbours.
Hook set_pixel_centre{0x8249F1A8, nullptr};
bool is_exact_copy(const Memory& memory, uint32_t draw, uint32_t device) {
    if (memory.get(draw + 4) != 0 || memory.get(draw + 8) >= 7) return false;  // not a single rectangle
    const uint32_t state = memory.get(0x8264C99C), shaders = state ? memory.get(state + 8) : 0, shader = shaders ? memory.get(shaders + 4) : 0, code = shader ? memory.get(shader + 48) : 0;
    if (!code) return false;
    const uint32_t file = memory.get(code + 4);
    constexpr uint32_t kHalfSizeEffects[] = {0x820BA820, 0x820BAA40, 0x820BAC98};
    constexpr uint32_t kCopies[] = {0x82074D10, 0x82077198, 0x820792F0, 0x8207EE10, 0x820750C0, 0x8207EB28, 0x820BB420, 0x820BCE48};
    if (std::ranges::contains(kHalfSizeEffects, file)) return true;
    const float width = std::bit_cast<float>(memory.get(device + 10504)) * 2, height = std::bit_cast<float>(memory.get(device + 10512)) * -2;
    const uint32_t whole = (picture_height() - 1) << 13 | (picture_width() - 1);
    return std::ranges::contains(kCopies, file) && std::abs(width - float(picture_width())) < 2 && std::abs(height - float(picture_height())) < 2 && (memory.get(device + 1160) & 0x3FFFFFF) == whole;
}
extern Hook draw;
void Draw(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t device = SharperImage() ? memory.get(0x8264C9F4) : 0;
    const bool exact = device && is_exact_copy(memory, ctx.r3.u32, device);
    if (exact) call(set_pixel_centre, ctx, base, {device, 1});
    draw.game(ctx, base);
    if (exact) call(set_pixel_centre, ctx, base, {device, 0});
}
Hook draw{0x823C2CF0, Draw};

// Map Select, once per frame: (menu). Y opens a list of all songs that are unlocked, X one of the stages that mods add.
void SongTitle(PPCContext& __restrict ctx, uint8_t* base);
extern Hook take_small;
Hook song_title{0x822BC0A8, SongTitle}, play_song{0x822BC950, nullptr}, play_sound{0x82273968, nullptr};
// What the game wants to know about a song, in its own memory: 8 bytes with the number of the file and what kind of name it has, then the title.
uint32_t own_song(PPCContext& ctx, uint8_t* base, uint32_t song) {
    constexpr uint32_t kLetters = 60, kSize = 8 + 2 * (kLetters + 2);
    static uint32_t all;
    const auto& songs = GetSongs();
    if (song - kFirstOwnSong >= songs.size()) return 0;
    if (!all) {
        const uint32_t block = call(take_small, ctx, base, {uint32_t(songs.size()) * kSize});
        if (!block) return 0;
        for (uint32_t i = 0; i < songs.size(); ++i) {
            const Memory memory{base};
            uint32_t at = block + i * kSize;
            memory.set(at, kFirstOwnMusic + i), memory.set(at + 4, 0);
            const auto put = [&](char16_t c) { base[at + 8] = uint8_t(c), base[at + 9] = uint8_t(c >> 8), at += 2; };  // little-endian
            put(0xFEFF);
            for (const char16_t c : songs[i].stem().u16string().substr(0, kLetters)) put(c);
            put(0);
        }
        all = block;
    }
    return all + (song - kFirstOwnSong) * kSize;
}

extern Hook song_file;
void SongFile(PPCContext& __restrict ctx, uint8_t* base) {
    if (const uint32_t own = own_song(ctx, base, ctx.r3.u32)) ctx.r3.u64 = own;
    else song_file.game(ctx, base);
}
Hook song_file{0x8218B1C0, SongFile};

void SongTitle(PPCContext& __restrict ctx, uint8_t* base) {
    if (const uint32_t own = own_song(ctx, base, ctx.r4.u32)) ctx.r3.u64 = own + 8;
    else song_title.game(ctx, base);
}

struct {
    bool open;
    int row, rested;
    uint32_t before, playing;  // songs, by their number in the game
} song_list;

std::string song_name(const Memory& memory, uint32_t at) {
    std::string name;
    for (at += 2; const uint32_t letter = memory.base[at] | memory.base[at + 1] << 8; at += 2) {  // little-endian, after FF FE
        if (letter < 0x80) name += char(letter);
        else if (letter < 0x800) name += {char(0xC0 | letter >> 6), char(0x80 | (letter & 63))};
        else name += {char(0xE0 | letter >> 12), char(0x80 | (letter >> 6 & 63)), char(0x80 | (letter & 63))};
    }
    if (name.starts_with('[')) name.erase(0, name.find("] ") == std::string::npos ? 0 : name.find("] ") + 2);
    return name;
}

// What the cursor does in one of the two lists. True when it moved.
bool move_in_list(uint32_t keys, int rows, int& row) {
    const int was = row;
    if (keys & 0x1001) row = (row + rows - 1) % rows;
    if (keys & 0x2002) row = (row + 1) % rows;
    if (keys & 0x4004) row = std::max(row - SongList::kPage, 0);
    if (keys & 0x8008) row = std::min(row + SongList::kPage, rows - 1);
    return row != was;
}

constexpr uint32_t kCursorSound = 9, kY = 0x10, kX = 0x80;  // buttons in the menus
struct {
    bool open;
    int row;
} stage_list;

// True while the list of stages is on the screen. The first row is the game's own stage under the cursor.
bool ChooseStage(PPCContext& ctx, uint8_t* base, uint32_t menu, uint32_t input) {
    constexpr uint32_t kPlace = 184, kStage = 192;
    const Memory memory{base};
    const auto& stages = GetStages();
    if (own_stage.number >= 0 && memory.get(menu + kStage) != stages[size_t(own_stage.number)].base) own_stage.number = -1;  // moved on
    const bool pressed = memory.get(input + 48) & kX;
    if (stages.empty() || (!stage_list.open && !pressed)) return false;
    if (!stage_list.open) {
        stage_list = {true, own_stage.number + 1};
        call(play_sound, ctx, base, {kCursorSound});
    } else {
        const bool moved = move_in_list(memory.get(input + 60), int(stages.size()) + 1, stage_list.row);
        const bool chosen = memory.get(input + 64), back = memory.get(input + 68) || pressed;
        if (chosen) {
            own_stage = {stage_list.row - 1, game_mode(memory)};
            if (own_stage.number >= 0) for (const uint32_t at : {kPlace, kStage}) memory.set(menu + at, stages[size_t(own_stage.number)].base);
        }
        stage_list.open = !chosen && !back;
        if (moved || !stage_list.open) call(play_sound, ctx, base, {kCursorSound});
    }
    SongList shown{{}, stage_list.row, "Stages", 290};  // beside the picture
    if (stage_list.open) {
        shown.titles.push_back("The game's own");
        for (const auto& stage : stages) shown.titles.push_back(stage.name);
    }
    ShowSongs(std::move(shown));
    return true;
}

// The stage from a mod that Map Select shows, or -1.
int shown_stage() { return stage_list.open ? stage_list.row - 1 : own_stage.number; }

// Puts the picture of a stage on one of the cards of Map Select: (menu, card, stage). Card 0 is the large one in front.
extern Hook show_card;
Hook get_picture{0x823BED78, nullptr};  // (package, number, "TX2D")
void ShowCard(PPCContext& __restrict ctx, uint8_t* base) {
    constexpr uint32_t kPictures = 64, kPackage = 72, kFront = 29;
    const Memory memory{base};
    const uint32_t menu = ctx.r3.u32, card = ctx.r4.u32;
    const int number = shown_stage();
    show_card.game(ctx, base);
    if (card || number < 0) return;
    uint32_t picture = call(get_picture, ctx, base, {memory.get(menu + kPackage), 31 - GetStages()[size_t(number)].base, 0x54583244});
    if (!picture) return;

    static std::map<int, uint32_t> textures;
    const auto [own, is_new] = textures.try_emplace(number, 0);
    const auto& file = GetStages()[size_t(number)].picture;
    if (is_new && !file.empty()) try {
            const uint32_t size = memory.get(picture + 52) + 16, width = memory.get16(size), height = memory.get16(size + 2);
            const auto pixels = rb2::modloader::read_picture(file, width, height);
            const Texture texture = new_texture(base, width, height, false);
            if (texture.at) std::ranges::copy(pixels, base + texture.pixels), own->second = texture.at;
        } catch (const std::exception& problem) {
            REXLOG_WARN("{}: {}", rb2::modloader::utf8(file), problem.what());
        }
    if (own->second) picture = own->second;
    memory.set(memory.get(memory.get(menu + kPictures) + 8) + kFront * 4, picture);
}
Hook show_card{0x822BC2B0, ShowCard};

// Writes the texts of Map Select and moves its pictures: (menu). For a stage from a mod its own name stands there, just for this call.
extern Hook draw_map_select;
void DrawMapSelect(PPCContext& __restrict ctx, uint8_t* base) {
    constexpr uint32_t kStage = 192, kLongest = 64;
    const Memory memory{base};
    const uint32_t menu = ctx.r3.u32, state = memory.get(menu + 84), stage_number = memory.get(menu + kStage);
    const int number = shown_stage();
    if (number < 0 || state < 2 || state > 5 || stage_number >= 14) return draw_map_select.game(ctx, base);
    const uint32_t files = memory.get(memory.get(menu + 20) + 80);  // the texts are in one of two
    for (uint32_t i = 0; i < 2; ++i) {
        if (memory.get(files + 368 + i * 4) != memory.get(menu + 48) || memory.get(files + 376 + i * 4)) continue;
        const uint32_t file = memory.get(files + 108 + i * 40), texts = memory.get(memory.get(file + 68) + 64) + memory.get(file + 48);
        static const uint32_t line = rex::kernel::ThreadState::Get()->GetAddressSpace()->SystemHeapAlloc(2 * (kLongest + 2), 16);
        write_text(base, line, GetStages()[size_t(number)].name, kLongest);
        return with_values(draw_map_select, ctx, base, {{texts + 16 + stage_number * 48, line - texts}});
    }
    draw_map_select.game(ctx, base);
}
Hook draw_map_select{0x822BB2D8, DrawMapSelect};

// Where the character select goes when all are chosen: (screen). Training went straight into the fight, on one stage only. As in the original port it
// has Map Select in between.
extern Hook after_characters;
void AfterCharacters(PPCContext& __restrict ctx, uint8_t* base) {
    constexpr uint32_t kTraining = 8, kNext = 88, kFight = 5, kMapSelect = 4;
    const Memory memory{base};
    const uint32_t next = ctx.r3.u32 + kNext;
    after_characters.game(ctx, base);
    if (memory.get(memory.get(0x8264C39C) + 12) == kTraining && memory.get(next) == kFight) memory.set(next, kMapSelect);
}
Hook after_characters{0x822A90A0, AfterCharacters};

extern Hook map_select;
void MapSelect(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t menu = ctx.r3.u32, input = memory.get(menu + 88), mode = game_mode(memory);
    auto& list = song_list;
    selection_done = true;
    if (memory.get(menu + 84) != 3 || !input || mode == 5 || mode == 6) {  // not choosing yet, or online
        list = {}, stage_list = {};
        if (memory.get(menu + 84) < 3 || mode == 5 || mode == 6) own_stage.number = -1;
        return map_select.game(ctx, base);
    }
    const auto game_without_keys = [&] { with_values(map_select, ctx, base, {{input + 60, 0}, {input + 64, 0}, {input + 68, 0}}); };
    if (!list.open && ChooseStage(ctx, base, menu, input)) return game_without_keys();
    constexpr uint32_t kSongs = 27, kOfStage = 56;
    const auto song = [](uint32_t index) { return index >= kSongs ? kFirstOwnSong + index - kSongs : index == kSongs - 1 ? kOfStage : 6 + index; };
    const uint32_t save = memory.get(memory.get(0x8264C2B8)) + 23272;
    const uint64_t unlocked = uint64_t(memory.get(save)) << 32 | memory.get(save + 4);
    std::vector<uint32_t> indices;
    for (uint32_t i = 0; i < kSongs; ++i)
        if (song(i) == kOfStage || unlocked >> song(i) & 1) indices.push_back(i);
    for (uint32_t i = 0; i < GetSongs().size(); ++i) indices.push_back(kSongs + i);

    const bool pressed = memory.get(input + 48) & kY;
    const auto play = [&](uint32_t id) { if (id != list.playing) call(play_song, ctx, base, {menu, list.playing = id}); };
    if (!list.open) {
        SongList hint;
        if (!GetStages().empty()) hint.stages = own_stage.number < 0 ? "More stages" : GetStages()[size_t(own_stage.number)].name;
        if (!pressed) return ShowSongs(std::move(hint)), map_select.game(ctx, base);
        list.open = true, list.rested = 0, list.before = list.playing = memory.get(menu + 196);
        list.row = int(std::ranges::find(indices, list.before, song) - indices.begin()) % int(indices.size());
        call(play_sound, ctx, base, {kCursorSound});
    } else {
        const bool moved = move_in_list(memory.get(input + 60), int(indices.size()), list.row);
        const uint32_t index = indices[size_t(list.row)];
        const bool chosen = memory.get(input + 64), back = memory.get(input + 68) || pressed;
        if (moved) list.rested = 0;
        else if (++list.rested == 24) play(song(index));
        if (chosen) {
            play(song(index)), memory.set(menu + 196, song(index));
            if (index < kSongs) memory.set(menu + 188, index);  // else LB and RB go on from the game's song before
        }
        else if (back) play(list.before);
        list.open = !chosen && !back;
        if (moved || !list.open) call(play_sound, ctx, base, {kCursorSound});
    }
    SongList shown{{}, list.row};
    if (list.open)
        for (const uint32_t index : indices) {
            const uint32_t own = own_song(ctx, base, song(index));
            shown.titles.push_back(song_name(memory, own ? own + 8 : call(song_title, ctx, base, {menu, song(index)})));
        }
    ShowSongs(std::move(shown));
    game_without_keys();
}
Hook map_select{0x822BA830, MapSelect};

// The save file's checksum: (pointer to the save file's pointer, 1 to write it before saving or 0 to check it after loading).
extern Hook save_checksum;
void SaveChecksum(PPCContext& __restrict ctx, uint8_t* base) {
    const bool saving = ctx.r4.u32, unlock = UnlockAll();
    uint8_t* const save = base + Memory{base}.get(ctx.r3.u32);
    if (saving && unlock) unlock_everything(save);
    save_checksum.game(ctx, base);
    if (!unlock) return;
    if (saving) UnlockedAll();
    else if (ctx.r3.u32) unlock_everything(save);
}
Hook save_checksum{0x82111EA8, SaveChecksum};

// A texture package is complete: (package). Its file is 64 bytes before +152, its pixels are at +228.
extern Hook textures_ready;
void TexturesReady(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t file = memory.get(ctx.r3.u32 + 152) - 64, pixels = memory.get(ctx.r3.u32 + 228);
    if (const auto* icons = PlayStationIcons() ? GetButtonIcons() : nullptr; icons && file != 0u - 64 && pixels) {
        const uint32_t size = 64 + memory.get(file + 20) + memory.get(file + 24) + memory.get(file + 28) + memory.get(file + 32);
        icons->replace({base + file, size}, {base + pixels, memory.get(file + 48)});
    }
    textures_ready.game(ctx, base);
}
Hook textures_ready{0x823BF058, TexturesReady};

Hook* const all[] = {&start_direct3d, &new_target, &new_picture, &time_zone, &read_language, &start_up, &give_time, &wait_for_chip, &name_texts, &after_characters, &console_memory, &console_memory_back, &textures_ready, &save_checksum, &read_pad, &map_select, &draw_map_select, &show_card, &get_picture, &song_title, &song_file, &clip_camera, &projection, &play_song, &play_sound, &next_block, &draw_bloom, &shrink_scene, &lay_over_scene, &set_pixel_centre, &draw, &find_commands, &change_state, &take_memory, &take_small, &free_memory, &make_effects, &draw_layer, &material_state, &state_message, &move_fighters, &find_file, &place_of_file, &make_room, &list_block, &make_heap, &form_under_cursor, &show_name, &move_sound, &take_picture, &load_picture, &find_forms, &strip_open, &strip_update, &strip_move, &strip_confirm, &enter_fight, &next_form, &next_fusion, &form_record, &loaded_record, &same_record, &find_display, &is_forbidden, &form_menu, &attack_names, &attack_bar, &skill_list, &find_rush, &remember_fighters};

}  // namespace

void ShowCharacter(PPCContext& ctx, uint8_t* base, uint32_t menu, const rb2::modloader::AddedForm& form) { show(ctx, base, menu, form.donor, &form); }
const rb2::modloader::AddedForm* GetAddedChoice(uint8_t* base, uint32_t row) { return in_rows()[(Memory{base}.get(row) & kAddedMask) >> kAddedShift]; }
void SetAddedChoice(uint8_t* base, uint32_t row, const rb2::modloader::AddedForm& form) { Memory{base}.set(row, (Memory{base}.get(row) & ~kAddedMask) | bits_for({base}, &form)); }

void ShowNames(const PPCContext& ctx, uint8_t* base, uint32_t object, uint32_t entry) {
    PPCContext own = ctx;
    own.r3.u64 = object, own.r4.u64 = entry;
    AttackNames(own, base);
}

uint32_t TakeMemory(const PPCContext& ctx, uint8_t* base, uint32_t size) {
    PPCContext own = ctx;
    own.r3.u64 = size;
    TakeSmall(own, base);
    return own.r3.u32;
}

void GiveBack(const PPCContext& ctx, uint8_t* base, uint32_t object) {
    PPCContext own = ctx;
    own.r3.u64 = Memory{base}.get(kSmallHeap), own.r4.u64 = Memory{base}.get(object - 4);
    FreeMemory(own, base);
}

void SelectionDone() { selection_done = true; }

bool InstallHooks(const GameCode& code) {
    std::vector<Hook*> hooks(std::begin(all), std::end(all));
    for (const auto more : {WorldEffectHooks(), ClipCameraHooks(), PhotoModeHooks(), SpaceFilmHooks(), Fps120Hooks(), FormExtrasHooks(), ModelExtrasHooks(), EffectPackHooks(), MovesetEventHooks(), SecondLookHooks(), AuraHooks(), CharacterSelectHooks(), SmallPictureHooks(), SelectFightersHooks(), CharacterListHooks(), UltimateItemHooks(), CustomSetHooks(), GiantHooks(), SkinningHooks(), TagTeamHooks(), tag_team::FightHooks(), OnlineHooks()}) hooks.insert(hooks.end(), more.begin(), more.end());
    for (Hook* hook : hooks) {
        const GameHook* place = code.hooks;
        while (place->address && place->address != hook->address) place++;
        if (!place->address) return false;
        hook->game = reinterpret_cast<PPCFunc*>(place->original);
        if (!hook->run) continue;
        for (const Hook* earlier : hooks) {  // two files may change the same function: the later one then calls the earlier one
            if (earlier == hook) break;
            if (earlier->address == hook->address && earlier->run) hook->game = earlier->run;
        }
        __atomic_store_n(place->replacement, reinterpret_cast<void*>(hook->run), __ATOMIC_RELEASE);
    }
    return true;
}
