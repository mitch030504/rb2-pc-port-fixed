// Tag Team. The game knows one fighter for each side. Each partner here is a complete second one, and whenever the game works on it, everything
// that belongs to it changes places with what the side's own fighter has there. So the game still sees one against one.
#include "tag_team_parts.h"

#include <rex/kernel/heap.h>
#include <rex/kernel/thread_state.h>
#include <rex/logging/log_category.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

#include "mods.h"
#include "pc_menu.h"
#include "planet_destruction.h"
#include "world_draw.h"

using namespace tag_team;

namespace {

// Memory for a crowd. The game has room for the models of twelve characters. What only the processor works with comes from where nothing else of the game
// is, and what the graphics card draws from what the game left over. All of it goes at once, with the fight.
constexpr uint32_t kGraphicsHeap = 0x8264C560, kHeader = 32;
extern Hook take_memory;
Hook free_memory{0x823B8BE8, nullptr};
uint32_t free_bytes(const Memory& memory, uint32_t heap) {
    uint32_t sum = 0;
    for (uint32_t block = memory.get(memory.get(heap) + 0x6C); block; block = memory.get(block + 4)) sum += memory.get(block - 8);
    return sum;
}
auto* memory_of(bool graphics) { return rex::kernel::ThreadState::Get()->GetAddressSpace()->LookupHeapByType(graphics, 0x10000); }
uint32_t new_memory(uint32_t size, bool graphics) {
    uint32_t at = 0;
    memory_of(graphics)->Alloc(size, 0x10000, rex::kernel::kMemoryAllocationReserve | rex::kernel::kMemoryAllocationCommit, rex::kernel::kMemoryProtectRead | rex::kernel::kMemoryProtectWrite, graphics, &at);
    return at;
}
struct Arena {
    struct Chunk {
        uint32_t start, next, end, heap, block;  // the last two only if it is from a heap of the game
        bool lent = false;                       // or it is a place that the game uses at other times
    };
    std::vector<Chunk> chunks;
    bool graphics;
    bool console = true;  // it has some that the game never asked for

    bool grow(const PPCContext& ctx, uint8_t* base, uint32_t size = 0x200000) {
        constexpr uint32_t kReserve = 6'000'000;  // the game needs some for effects and transformations
        const Memory memory{base};
        uint32_t start = 0;
        if (console) start = new_memory(size, graphics);
        if (start) return chunks.push_back({start, start, start + size, 0, 0}), true;
        if (graphics) console = false;
        for (const uint32_t heap : {kGraphicsHeap, kMainHeap})
            if (const uint32_t block = graphics && free_bytes(memory, heap) > kReserve + size ? call(take_memory, ctx, base, {memory.get(heap), size, 0x1000, 0}) : 0) {
                start = memory.get(block + 16);
                return chunks.push_back({start, start, start + size, heap, block}), true;
            }
        return false;
    }
    // Whether there is or can be made room for this much, without the small rests that nothing large fits into.
    bool has(const PPCContext& ctx, uint8_t* base, uint32_t size) {
        const auto left = [&] {
            uint32_t sum = 0;
            for (const Chunk& chunk : chunks) sum += chunk.end - chunk.next < 500'000 ? 0 : chunk.end - chunk.next;
            return sum;
        };
        while (left() < size)
            if (!grow(ctx, base)) return false;
        return true;
    }
    uint32_t take(const PPCContext& ctx, uint8_t* base, uint32_t heap, uint32_t size, uint32_t align) {
        const Memory memory{base};
        const auto place = [&](const Chunk& chunk) { return (chunk.next + kHeader + align - 1) & ~(align - 1); };
        const auto fits = [&](const Chunk& chunk) { return place(chunk) + size <= chunk.end; };
        auto chunk = std::ranges::find_if(chunks, fits);
        if (chunk == chunks.end()) {
            if (!grow(ctx, base, std::max(size + 0x1000, 0x200000u)) || !fits(chunks.back())) return 0;
            chunk = chunks.end() - 1;
        }
        const uint32_t at = place(*chunk), block = at - kHeader;
        chunk->next = at + size;
        memory.set(block, heap), memory.set(block + 4, kFromCrowd), memory.set(block + 8, size), memory.set(block + 12, size), memory.set(block + 16, at), memory.set(at - 4, block);
        return block;
    }
    void empty(const PPCContext& ctx, uint8_t* base) {
        for (Chunk& chunk : chunks) {
            chunk.next = chunk.start;
            if (chunk.block) call(free_memory, ctx, base, {Memory{base}.get(chunk.heap), chunk.block});
        }
        std::erase_if(chunks, [](const Chunk& chunk) { return chunk.block || chunk.lent; });
    }
};
Arena work{{}, false}, pictures{{}, true};
thread_local bool for_crowd = false;  // what is asked for now belongs to a crowd

// (heap, size, alignment, 0) gives the block
void TakeForCrowd(PPCContext& __restrict ctx, uint8_t* base) {
    const uint32_t heap = ctx.r3.u32, size = ctx.r4.u32, align = std::max(ctx.r5.u32, 16u);
    if (!for_crowd) return take_memory.game(ctx, base);
    if (heap != Memory{base}.get(kGraphicsHeap)) return void(ctx.r3.u64 = work.take(ctx, base, heap, size, align));
    // Each part of a model is there three times, for one to be drawn while the next one is made ready. In a crowd all three are the same.
    // shortcut: a slow graphics card may show half of a new pose for one picture, use two when there is memory for them
    static uint32_t last = 0, times = 0, block = 0;
    times = size == last && times < 3 ? times + 1 : 1, last = size;
    if (times == 1) block = pictures.take(ctx, base, heap, size, align);
    ctx.r3.u64 = block;
}
Hook take_memory{0x823B8908, TakeForCrowd};

Hook new_fighter{0x821B37D0, nullptr}, new_part_1{0x821B15F8, nullptr}, new_part_2{0x821B14C8, nullptr}, new_part_3{0x821B0EE0, nullptr}, new_part_4{0x821B0DB0, nullptr},
    new_input{0x821AB5C0, nullptr}, new_camera{0x8219D9F0, nullptr}, new_display{0x821AEA18, nullptr}, new_sound{0x822063B0, nullptr}, new_computer{0x822581D0, nullptr}, load_character{0x82176D40, nullptr},
    use_character{0x8226CC68, nullptr}, change_character{0x8226CCD8, nullptr}, use_files{0x8226BB60, nullptr}, link{0x82131200, nullptr}, unlink{0x82173ED8, nullptr}, release_character{0x8226CF30, nullptr}, clear_aside{0x8226CB00, nullptr};

void set_up(const PPCContext& ctx, uint8_t* base, Partner& partner) {
    const Memory memory{base};
    const uint32_t side = partner.side, words = 0x826497E0;
    std::array<uint8_t, 24> before, made;
    std::copy_n(base + words, 24, before.begin());
    partner.fighter = TakeMemory(ctx, base, kFighterSize);
    call(new_fighter, ctx, base, {partner.fighter, side, side});
    memory.set(partner.fighter, 0x820D0FC0);
    call(new_part_1, ctx, base, {partner.fighter + 0x1900}), call(new_part_2, ctx, base, {partner.fighter + 0x1A60});
    call(new_part_3, ctx, base, {partner.fighter}), call(new_part_4, ctx, base, {partner.fighter});
    std::copy_n(base + words, 24, made.begin()), std::copy_n(before.begin(), 24, base + words);
    memory.set(partner.fighter + 28, partner.member);

    partner.input = TakeMemory(ctx, base, kInputSize), call(new_input, ctx, base, {partner.input, side});
    memory.set(partner.input + 0x2D4, 2), memory.set(partner.input + 0x930, 0), memory.set(partner.input + 0x2B0, 0);  // steered by the computer
    partner.camera = TakeMemory(ctx, base, kCameraSize), call(new_camera, ctx, base, {partner.camera, side});
    memory.set(partner.camera + 4, side), memory.set(partner.camera + 8, 1 - side);
    partner.display = TakeMemory(ctx, base, kDisplaySize), call(new_display, ctx, base, {partner.display, side});
    if (!partner.crowd()) partner.sound = TakeMemory(ctx, base, 12), call(new_sound, ctx, base, {partner.sound, side});
    partner.computer = TakeMemory(ctx, base, 12), call(new_computer, ctx, base, {partner.computer});
    memory.set(memory.get(memory.get(partner.computer + 8) + (1 - side) * 4) + 0x18, 0);  // the other one of the two only fills the place
    std::copy_n(base + memory.get(kThinking), kThinkingSize, partner.thinking.begin());

    // What it has in the place of its side. The records start as those of the side's own fighter.
    const auto all = places(memory, side, partner.crowd() ? &partner : nullptr);
    partner.kept.clear();
    for (const auto& [at, size] : all) partner.kept.insert(partner.kept.end(), base + at, base + at + size);
    const auto kept = [&](size_t which) {
        size_t at = 0;
        for (size_t i = 0; i < which; ++i) at += all[i].size;
        return partner.kept.data() + at;
    };
    const auto keep = [&](size_t which, uint32_t value, size_t word = 0) { *reinterpret_cast<uint32_t*>(kept(which) + word * 4) = __builtin_bswap32(value); };
    std::copy_n(made.begin() + side * 12, 12, kept(0));
    keep(1, partner.fighter), keep(2, partner.fighter), keep(3, partner.input), keep(4, partner.camera), keep(5, partner.display);
    if (!partner.crowd()) keep(6, partner.sound);
    keep(8, ~0u, 0x98 / 4), keep(8, ~0u, 0x9C / 4), keep(8, ~0u, 0xA0 / 4), keep(8, ~0u, 0xA4 / 4);
    keep(9, memory.get(memory.get(partner.computer + 8) + side * 4)), keep(10, 0);

    if (partner.crowd()) {  // voice and effects are those of the member it is a copy of
        const auto same = std::ranges::find_if(partners, [&](const Partner& other) { return !other.crowd() && other.side == side && int(other.member) == partner.like; });
        size_t at = 0;
        for (size_t i = 0; i < 14; at += all[i++].size)
            if (same != partners.end() && (i == 6 || i > 10)) std::copy_n(same->kept.begin() + std::ptrdiff_t(at), all[i].size, partner.kept.begin() + std::ptrdiff_t(at));
        std::copy_n(base + choice_of(memory, side, uint32_t(partner.like)), kChosenSize, kept(14)), std::copy_n(base + member_record(memory, side, uint32_t(partner.like)), kMemberSize, kept(15));
        partner.block.assign(kBlock, 0);
        return;
    }

    // The tables for the effects of its character, empty, and the list of places in them.
    const uint32_t effects = memory.get(kEffects), of_side = all[12].at;
    const uint32_t from[] = {memory.get(of_side), memory.get(of_side + 4), memory.get(of_side + 8), memory.get(of_side + 12), memory.get(all[13].at)};
    const uint32_t sizes[] = {memory.get(effects + 0xD4) * kEntry, memory.get(effects + 0xE4) * kEntry, memory.get(effects + 0xF8) * kEntry, 0x30, memory.get(effects + 0x108) * kEntry};
    for (size_t i = 0; i < 5; ++i) {
        partner.tables[i] = TakeMemory(ctx, base, sizes[i]);
        std::memset(base + partner.tables[i], 0, sizes[i]);
        if (i < 4) keep(12, partner.tables[i], i); else keep(13, partner.tables[i]);
    }
    for (size_t i = 4; i < 9; ++i) keep(12, 0, i);
    for (uint32_t i = 0; i < memory.get(effects + 8); ++i) {
        const uint32_t entry = memory.get(all[11].at + i * 4);
        for (size_t j = 0; j < 5; ++j)
            if (entry - from[j] < sizes[j]) keep(11, partner.tables[j] + entry - from[j], i);
    }
}

uint32_t loader_of(const Memory& memory) { return memory.get(memory.get(memory.get(kBattle) + 0x34) + 4); }

// The files of the characters: three places in memory (pools), each with a row for every character. The game has five rows. Two more are known to it
// from the start, and get their memory with the first Tag Team fight.
constexpr uint32_t kRows = 5, kMoreRows = 2, kPlaces = 7, kFree = 0x74;  // places: for all characters that are loaded
bool wide = false;  // the tables have those rows
std::array<uint32_t, 3> more{};  // the memory for the additional rows
std::array<bool, 3> of_main{};    // that comes from the game's main heap

// The console's memory goes back when no fight can use it any more. Films and the pictures of our own need some too.
void give_back() {
    for (size_t i = 0; i < 3; ++i)
        if (more[i]) memory_of(i > 0)->Release(std::exchange(more[i], 0));
    for (const Arena::Chunk& chunk : pictures.chunks) memory_of(true)->Release(chunk.start);
    pictures.chunks.clear(), pictures.console = true;
    LendPlanetMemory(false);
}

extern Hook new_pool;
void NewPool(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t pool = ctx.r3.u32, columns = ctx.r6.u32;
    if (ctx.r7.u32 != kRows) return new_pool.game(ctx, base);
    give_back();  // these tables are new, nothing is in the old ones
    wide = TagTeam() > 1;
    if (!wide) return new_pool.game(ctx, base);
    ctx.r7.u64 = kRows + kMoreRows;
    new_pool.game(ctx, base);
    memory.set(pool + 0x14, columns * kRows), memory.set(pool + 0x1C, kRows);
}
Hook new_pool{0x82177270, NewPool};

uint32_t rows(const Memory& memory) { return memory.get(memory.get(memory.get(memory.get(loader_of(memory) + 0x78) + 0x10) + 12) + 0x1C); }
void more_rows(const PPCContext& ctx, uint8_t* base) {
    const Memory memory{base};
    if (rows(memory) > kRows) return;
    const uint32_t pools = memory.get(memory.get(loader_of(memory) + 0x78) + 0x10) + 4;
    // The first place is only read by the processor, so it can be where nothing else of the game is. The other two take what the game never asked the console
    // for, and keep it until give_back(). When 120 FPS or large stages have that, the main heap has room until the fight ends.
    constexpr uint32_t kReserve = 6'000'000;
    for (uint32_t i = 0; i < 3; ++i) {
        const uint32_t pool = memory.get(pools + i * 4), columns = memory.get(pool + 0x18);
        uint32_t size = 0;
        const auto each = [&](bool write) {
            size = 0;
            for (uint32_t file = 0; file < kMoreRows * columns; ++file) {
                const uint32_t like = memory.get(pool + 0x10) + file % columns * 20, now = like + (kRows + file / columns) * columns * 20, step = memory.get(like + 16);
                size = (size + step - 1) / step * step;
                if (write) memory.set(now + 8, more[i] + size), memory.set(now + 12, memory.get(like + 12)), memory.set(now + 16, step);
                size += memory.get(like + 12);
            }
        };
        each(false);
        if (!more[i]) more[i] = new_memory(size, i > 0);
        if (!more[i] && free_bytes(memory, kMainHeap) > size + kReserve)
            if (const uint32_t block = call(take_memory, ctx, base, {memory.get(kMainHeap), size, 0x1000, 0})) more[i] = memory.get(block + 16), of_main[i] = true;
        if (!more[i]) return;
        each(true);
        if (i) WidenHeap(memory, 4 - i, more[i], size);
    }
    for (uint32_t i = 0; i < 3; ++i) {
        const uint32_t pool = memory.get(pools + i * 4);
        memory.set(pool + 0x14, memory.get(pool + 0x18) * (kRows + kMoreRows)), memory.set(pool + 0x1C, kRows + kMoreRows);
    }
}

// How many fight at once: a replay has as many as its fight had.
int mode(const Memory& memory) { return replays(memory) && knows_replay(memory) ? kept.mode : TagTeam(); }

// Only fights from the Battle menu, with a team: not online, not the replay of an ordinary fight, not the Galaxy mode, not a Single Battle.
bool team_battle(const Memory& memory) {
    const uint32_t setup = setup_of(memory);
    if (replays(memory) && !knows_replay(memory)) return false;
    return wide && !memory.get(setup + 0x10) && std::max(memory.get(setup + 0x5AC), memory.get(setup + 0xBE8 + 0x5AC)) > 1;
}
// How many of a side's team fight at once. In Battle Royale the smaller team counts for both, for the crowd fills them up.
uint32_t side_size(const Memory& memory, uint32_t side) {
    if (!team_battle(memory)) return 1;
    const uint32_t size = memory.get(side_setup(memory, side) + 0x5AC), other = memory.get(side_setup(memory, side ^ 1) + 0x5AC), most = rows(memory) > kRows ? 3 : 2;
    if (mode(memory) > 3) return std::min({size, other, kRoyaleTeam, most});
    // A replay has no more than its fight had: up to 1.9.1 the smaller team counted for both.
    return std::min({size, uint32_t(mode(memory)), most, replays(memory) ? std::max(uint32_t(kept.pressed.size() / 2), 1u) : most});
}
uint32_t team_size(const Memory& memory) { return std::max(side_size(memory, 0), side_size(memory, 1)); }
uint32_t ask_for(const PPCContext& ctx, uint8_t* base, uint32_t side, uint32_t member) {
    const Memory memory{base};
    return call(load_character, ctx, base, {loader_of(memory), 0, side, choice_of(memory, side, member)});
}
bool files_ready(const Memory& memory, uint32_t key) { return key == ~0u || !memory.get(memory.get(loader_of(memory) + (key + 30) * 4) + 0xC0); }

// Asks for the partners' files while the loading screen is still there: true when all are in.
bool load_files(const PPCContext& ctx, uint8_t* base) {
    const Memory memory{base};
    if (!partners.empty()) return true;  // a fight again
    if (asked.empty()) {
        if (team_size(memory) > 1 && mode(memory) < 4) more_rows(ctx, base);
        for (uint32_t member = 1; member < team_size(memory); ++member)
            for (uint32_t side = 0; side < 2; ++side) asked.push_back(member < side_size(memory, side) ? ask_for(ctx, base, side, member) : ~0u);
    }
    return std::ranges::all_of(asked, [&](uint32_t key) { return files_ready(memory, key); });
}

// The effects of a character: (its files). A copy shares them with the member that has them already.
extern Hook use_effects;
void UseEffects(PPCContext& __restrict ctx, uint8_t* base) {
    if (!for_crowd) use_effects.game(ctx, base);
}
Hook use_effects{0x8226B6E8, UseEffects};

constexpr uint32_t kDrawing = 0x8264C9BC, kCommands = 364;
uint32_t commands[2] = {};  // where it writes them without a crowd
bool lent = false;          // the last row of files is given to the crowd
constexpr uint32_t kCommandBytes = 7'000'000;

// The game does not look whether what it wants drawn fits into its place. When that is nearly full, the rest of the models is left out of the picture.
extern Hook draw_item;
void DrawItem(PPCContext& __restrict ctx, uint8_t* base) {
    constexpr uint32_t kStore = 344, kWhich = 8, kUsed = 12, kForTheRest = 1'800'000;
    const Memory memory{base};
    const uint32_t store = memory.get(kDrawing) + kStore;
    if (commands[0] && memory.get(store + kUsed + memory.get(store + kWhich) * 4) > kCommandBytes - kForTheRest) return void(ctx.r3.u64 = 0);
    draw_item.game(ctx, base);
}
Hook draw_item{0x823C94D0, DrawItem};

// The work on models that other threads do is noted in a list with room for 2048, and nobody looks whether it is full.
constexpr uint32_t kJobs = 0x8264C9C0, kJobList = 196, kJobCount = 204, kMoreJobs = 8192;
uint32_t few_jobs = 0;  // the game's own list, while there is a crowd
void change_jobs(const Memory& memory, uint32_t list) {
    const uint32_t jobs = memory.get(kJobs), before = memory.get(jobs + kJobList);
    std::copy_n(memory.base + before, memory.get(jobs + kJobCount) * 16, memory.base + list);
    memory.set(jobs + kJobList, list);
}

// The skeletons move, and then the bodies with them: (fight), or whatever has eight models at the places where that has those of its actors.
uint32_t eight = 0;  // such a thing, for the crowd
// Bodies are the most expensive part of a crowd. The nearest ones move in each tick, of the others those that have waited longest.
constexpr size_t kOfTheRest = 8;
std::array<uint32_t, kMost> waits;  // since when, by number
std::vector<uint32_t> moving;       // bodies of this tick
void choose_moving(const Memory& memory) {
    static uint32_t now = 0;
    ++now, moving.clear();
    const auto move = [&](int id) { waits[size_t(id)] = now, moving.push_back(memory.get(partners[size_t(id) - 2].model + 0x10)); };
    std::vector<int> rest;
    if (crowd_by_distance.size() + (members - 1) * 2 != partners.size()) crowd_by_distance.clear();  // before the first tick of a fight
    for (size_t i = (members - 1) * 2; i < partners.size() && crowd_by_distance.empty(); ++i) move(int(i) + 2);
    for (size_t i = 0; i < crowd_by_distance.size(); ++i)
        if (i < size_t(kNear)) move(crowd_by_distance[i]); else rest.push_back(crowd_by_distance[i]);
    std::ranges::stable_sort(rest, {}, [](int id) { return waits[size_t(id)]; });
    for (size_t i = 0; i < std::min(rest.size(), kOfTheRest); ++i) move(rest[i]);
}
template <Hook* hook, bool skeletons>
void MoveModels(PPCContext& __restrict ctx, uint8_t* base) {
    constexpr uint32_t kModel = 0x34, kFirst = 2, kEach = 6;  // the first two would stand still when the sides' own fighters do
    const Memory memory{base};
    const PPCContext own_call = ctx;
    hook->game(ctx, base);
    if (!eight) return;
    if (skeletons) choose_moving(memory);
    for (size_t i = 0; i < moving.size(); i += kEach) {
        for (uint32_t j = 0; j < kEach; ++j) memory.set(eight + kModel + (kFirst + j) * kBlock, i + j < moving.size() ? moving[i + j] : 0);
        call(*hook, own_call, base, {eight});
    }
}
extern Hook move_skeletons, move_bodies;
Hook move_skeletons{0x82196D78, MoveModels<&move_skeletons, true>}, move_bodies{0x82196F88, MoveModels<&move_bodies, false>};

void set_rows(const Memory& memory, uint32_t pool, uint32_t count) { memory.set(pool + 0x14, memory.get(pool + 0x18) * count), memory.set(pool + 0x1C, count); }

// Battle Royale: the rest of each side are copies of its team, with the same files and a model of their own.
void make_crowd(const PPCContext& ctx, uint8_t* base) {
    LendPlanetMemory(true);
    const Memory memory{base};
    const uint32_t models = memory.get(memory.get(kBattle) + 0x34), unused = models + 0x18, used = models + 0xC;
    const auto model_at = [&](uint32_t place) { return models + 0x3C + place * 4; };
    const auto files_of = [&](uint32_t side, int member) {
        for (const auto& partner : partners)
            if (!partner.crowd() && partner.side == side && int(partner.member) == member) return memory.get(loader_of(memory) + (partner.key + 30) * 4);
        return memory.get(loader_of(memory) + (memory.get(side_setup(memory, side) + 0xE20) + 30) * 4);
    };
    for (uint32_t place = kHeld; place < kCrowdModel + 2; ++place) call(unlink, ctx, base, {unused, memory.get(model_at(place)) + 4});
    for (uint32_t side = 0; side < 2; ++side)
        for (uint32_t member = 0; member < members; ++member) memory.set(held.emplace_back(files_of(side, int(member)) + 0x8C + kHeld * 4), 1);
    for (uint32_t* one : {&shown, &unshown}) *one = TakeMemory(ctx, base, kSeenSize), std::memset(base + *one, 0, kSeenSize), set_float(memory, *one + kAlpha, 1);
    base_byte(memory, shown + kShown) = 2;
    // The files of a fifth character have room too, for a transformation. The crowd takes it, and there are no transformations then.
    const uint32_t pools = memory.get(memory.get(loader_of(memory) + 0x78) + 0x10) + 4;
    const auto last_file = [&](uint32_t pool, uint32_t file) { return memory.get(pool + 0x10) + ((kRows - 1) * memory.get(pool + 0x18) + file) * 20; };
    bool spare = rows(memory) == kRows;
    for (uint32_t i = 0; i < 3; ++i)
        for (uint32_t pool = memory.get(pools + i * 4), file = 0; file < memory.get(pool + 0x18); ++file) spare = spare && !memory.get(last_file(pool, file) + 4);
    lent = spare;
    for (uint32_t i = 0; i < 3 && spare; ++i) {
        const uint32_t pool = memory.get(pools + i * 4), columns = memory.get(pool + 0x18), last = last_file(pool, columns - 1);
        const uint32_t start = memory.get(last_file(pool, 0) + 8), end = memory.get(last + 8) + memory.get(last + 12);
        if (end > start) pictures.chunks.push_back({start, start, end, 0, 0, true});
        set_rows(memory, pool, kRows - 1);
    }
    constexpr uint32_t kModels = 3'500'000, kRest = 5'000'000;  // two fighters at most
    for (uint32_t i = 0; i < 2; ++i) {
        const uint32_t block = pictures.take(ctx, base, 0, kCommandBytes, 0x80), at = memory.get(kDrawing) + kCommands + i * 4;
        if (!block) return;
        commands[i] = memory.get(at), memory.set(at, memory.get(block + 16));
    }
    if (!work.has(ctx, base, kRest)) return;
    eight = memory.get(work.take(ctx, base, 0, 8 * kBlock, 16) + 16), std::memset(base + eight, 0, 8 * kBlock);
    few_jobs = memory.get(memory.get(kJobs) + kJobList), change_jobs(memory, memory.get(work.take(ctx, base, 0, kMoreJobs * 16, 16) + 16));
    for (uint32_t number = members; number < uint32_t(kRoyale); ++number)
        for (uint32_t side = 0; side < 2; ++side) {
            if (side == 0 && (!pictures.has(ctx, base, kModels) || !work.has(ctx, base, kRest))) return;  // large characters: fewer of them
            const int like = int(number % members);
            const uint32_t files = files_of(side, like), place = kCrowdModel + side;
            Partner& partner = partners.emplace_back(Partner{.side = side, .member = kCrowdMember, .slot = 0, .like = like, .user = files + 0x8C + place * 4});
            for_crowd = true;
            set_up(ctx, base, partner);
            partner.model = TakeMemory(ctx, base, kModelSize);
            std::copy_n(base + memory.get(model_at(place)), kModelSize, base + partner.model);
            memory.set(partner.model + 4, 0), memory.set(partner.model + 8, 0);
            partner.state = Partner::kLive;
            const int id = int(partners.size()) + 1;
            names[id] = names[side];
            for (int other = int(side) + 2; other < int(members) * 2; other += 2)
                if (int(partners[size_t(other) - 2].member) == like) names[id] = names[other];
            put(memory, side, id - 2);
            memory.set(model_at(place), partner.model);
            call(use_files, ctx, base, {partner.model, files, side, 1}), call(link, ctx, base, {used, partner.model + 4});
            std::copy_n(base + files + 0xD4, 0x98, base + side_setup(memory, side) + 0xD80);
            memory.set(side_setup(memory, side) + 0xE18, place), memory.set(side_setup(memory, side) + 0xE20, memory.get(files + 0xBC));
            put(memory, side, -1);
            for_crowd = false;
        }
}

// Before the fight: true when all partners are there, or will not be.
bool load(const PPCContext& ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t fight = fight_of(memory);
    if (!fight) return true;
    if (owner != fight) {
        acts.fill(true), crowd_by_distance.clear();
        owner = fight, partners.clear(), in_place[0] = in_place[1] = -1;
        std::ranges::fill(target, 0);  // those of the fight before may not be there yet
        for (uint32_t side = 0; side < 2; ++side) own[side] = first[side] = memory.get(fight + kActors + side * 4);
        members = team_size(memory);
        if (members > 1 && mode(memory) < 4) more_rows(ctx, base);
        for (uint32_t member = 1; member < members; ++member)
            for (uint32_t side = 0; side < 2; ++side) partners.push_back({side, member, (member == 1 ? 6 : 4) + side});
        for (size_t i = 0; i < partners.size(); ++i) {
            set_up(ctx, base, partners[i]);
            if (partners[i].member >= side_size(memory, partners[i].side)) partners[i].state = Partner::kAbsent;
            if (i < asked.size() && asked[i] != ~0u) partners[i].key = asked[i], partners[i].state = Partner::kLoading;
        }
        asked.clear();
    }
    for (size_t i = 0; i < partners.size(); ++i) {
        auto& partner = partners[i];
        if (partner.state == Partner::kLive || partner.state == Partner::kAbsent) continue;
        if (partner.state == Partner::kNone) {
            // A fight again: the game put the last models of the sides' own fighters aside, and only clears them away in a fight.
            if (!room(ctx, base)) return call(clear_aside, ctx, base, {memory.get(memory.get(kBattle) + 0x34)}), false;
            partner.key = ask_for(ctx, base, partner.side, partner.member);
            if (partner.key != ~0u) partner.state = Partner::kLoading;
            return false;
        }
        const uint32_t entry = memory.get(loader_of(memory) + (partner.key + 30) * 4);
        if (!files_ready(memory, partner.key)) return false;
        put(memory, partner.side, int(i));
        const uint32_t models = memory.get(memory.get(kBattle) + 0x34), setup = side_setup(memory, partner.side);
        if (int(memory.get(setup + 0xE18)) >= 0) {
            call(change_character, ctx, base, {models, entry, partner.side, 0});
        } else {
            memory.set(setup + 0xE18, call(use_character, ctx, base, {models, entry})), memory.set(setup + 0xE20, partner.key);
            std::copy_n(base + entry + 0xD4, 0x98, base + setup + 0xD80);
        }
        put(memory, partner.side, -1);
        if (const uint32_t at = fight + kActors + partner.slot * 4; memory.get(at) != partner.fighter) partner.helper = memory.get(at);
        memory.set(fight + kActors + partner.slot * 4, partner.fighter), memory.set(fight + kActorsToo + partner.slot * 4, partner.fighter);
        partner.state = Partner::kLive;
        return false;
    }
    if (mode(memory) > 3 && team_battle(memory) && held.empty()) make_crowd(ctx, base);
    return true;
}

// The two screens that wait for the fighters, the one with the names and the one after it: (screen). Whichever is the last waits for the partners too.
template <Hook* hook, uint32_t ready>
void Loading(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const auto there = [&](uint32_t side) { return int(memory.get(side_setup(memory, side) + 0xE18)) >= 0; };
    const uint32_t step = memory.get(ctx.r3.u32 + 0x2C);
    if (step == 1) asked.clear();
    if (mode(memory) > 1 && ready == 5 && (step == 2 || step == 3) && !load_files(ctx, base)) return;  // the flight over the map comes next
    if (mode(memory) > 1 && step - ready < 2 && there(0) && there(1) && !load(ctx, base)) return;
    hook->game(ctx, base);
}
extern Hook loading, names_loading;
Hook loading{0x82233F60, Loading<&loading, 6>}, names_loading{0x822317C0, Loading<&names_loading, 5>};

void with_crowd(const Memory& memory, const Hook& method, const PPCContext& ctx) {
    constexpr uint32_t kFirstMethod = 0x820D0FC0 + 0x28;  // that one all do
    Pair pair(memory);
    in_pairs(int(members) * 2, [&](int id) {
        const uint32_t fighter = fighter_of(id);
        if (!acts[size_t(id)] || (memory.get(kFirstMethod) != method.address && !(base_byte(memory, fighter + kShown) & 1))) return;
        pair.next(id, target[id]);
        call(method, ctx, memory.base, {fighter});
    });
}
template <Hook* hook>
void Method(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t fighter = ctx.r3.u32;
    const PPCContext own_call = ctx;
    const bool round = std::exchange(rounds, false);  // what it calls itself is only for this one
    {
        const Duel duel(memory, fighter);
        hook->game(ctx, base);
    }
    // After the last one of them, the crowd does it.
    if (round && !partners.empty() && fighter == (members > 1 ? partners[1].fighter : own[1])) with_crowd(memory, *hook, own_call);
    rounds = round;
}
#define METHOD(address) \
    extern Hook method_##address; \
    Hook method_##address{0x##address, Method<&method_##address>};
METHOD(821B5D88) METHOD(821B08F0) METHOD(821B5E98) METHOD(821B5ED0) METHOD(821B0928) METHOD(821B6000) METHOD(821B6038) METHOD(821B0640) METHOD(821B3F50) METHOD(821B4800) METHOD(821B6080) METHOD(821B6210)
METHOD(821B63A0) METHOD(821B69D0) METHOD(821B72F8) METHOD(821B7348) METHOD(821B74E0) METHOD(821B7518) METHOD(821B80D8) METHOD(821B8688) METHOD(821B8AE0) METHOD(821B0798) METHOD(821B90A8) METHOD(821B0808)

// A fighter begins something: (fighter, action). With a crowd there is no room for the files of other forms, so nobody transforms, fuses or changes places.
template <Hook* hook>
void Begin(PPCContext& __restrict ctx, uint8_t* base) {
    constexpr uint32_t kFirstChange = 0x9C, kChanges = 9;
    if (held.empty() || ctx.r4.u32 - kFirstChange >= kChanges) Method<hook>(ctx, base);
}
extern Hook begin, begin_now;
Hook begin{0x821B0790, Begin<&begin>}, begin_now{0x821B0780, Begin<&begin_now>};

// What a fighter can turn into: (the list to fill). The players and the computer choose from it. Only the sides' own fighters fuse, while their mate is free.
extern Hook list_forms;
void ListForms(PPCContext& __restrict ctx, uint8_t* base) {
    constexpr uint32_t kFusions = 124, kMateOf = 156;
    const Memory memory{base};
    const uint32_t list = ctx.r3.u32, side = memory.get(list);
    list_forms.game(ctx, base);
    if (partners.empty() || side > 1 || (in_place[side] < 0 && fuses(memory, int(side)))) return;
    for (uint32_t i = 0; i < 4; ++i) {
        const uint32_t mate = memory.get(list + kMateOf + i * 4);
        bool free = false;
        for (int id = int(side) + 2; id < count() && in_place[side] < 0 && held.empty(); id += 2) {
            if (partners[size_t(id) - 2].member != mate || !stands(memory, id)) continue;
            free = !in_scene(memory, id) && !memory.get(fighter_of(id) + kChange);
            for (int other = int(side) ^ 1; other < count(); other += 2) free = free && !(target[other] == id && there(other) && in_scene(memory, other));
        }
        if (!free) memory.set(list + kFusions + i * 4, ~0u), memory.set(list + kMateOf + i * 4, ~0u);
    }
}
Hook list_forms{0x821AF5F0, ListForms};

// Who lost its place gets it back.
void take_back(const Memory& memory) {
    for (int id = 2; id < count(); ++id)
        if (fighter_of(id) == first[id & 1]) change_places(memory, id);
}

// All goes back for a fight again: (battle). Who changed its form gets the chosen one again.
extern Hook fight_again;
void FightAgain(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    take_back(memory);
    fight_again.game(ctx, base);
    for (const auto& [object, entry] : {names[0], names[1]})
        if (!partners.empty() && object) ShowNames(ctx, base, object, entry);
    for_partners(memory, [&](Partner& partner) {
        if (partner.crowd()) return;
        const uint32_t now = side_setup(memory, partner.side) + 0xD80, chosen = choice_of(memory, partner.side, partner.member);
        if (std::memcmp(base + now, base + chosen, 12) || std::memcmp(base + now + 0x18, base + chosen + 0x18, 20)) partner.state = Partner::kNone;
    });
}
Hook fight_again{0x8218E258, FightAgain};

// A fighter changes its form, step by step: (fighter). It waits before its files are asked for until there is room.
template <Hook* hook>
void ChangeForm(PPCContext& __restrict ctx, uint8_t* base) {
    if (!partners.empty() && Memory{base}.get(ctx.r3.u32 + kChange) == kAsks && !room(ctx, base)) return;
    hook->game(ctx, base);
}
extern Hook change_form, change_form_too;
Hook change_form{0x821B3418, ChangeForm<&change_form>}, change_form_too{0x821B1A08, ChangeForm<&change_form_too>};

// The battle ends: (battle). The game puts away its own things, then the partners' go.
extern Hook end_battle;
Hook stop_sounds{0x82204D30, nullptr}, empty_effects{0x82244AB8, nullptr}, clear_effects{0x82246AE8, nullptr}, end_input{0x821AB6A8, nullptr}, end_fighter{0x821B0640, nullptr}, end_sound{0x82188B78, nullptr}, end_computer{0x82258150, nullptr};
void EndBattle(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const PPCContext own_call = ctx;
    std::vector<Partner> gone;
    if (!partners.empty()) {
        put(memory, 0, -1), put(memory, 1, -1), take_back(memory);
        for (uint32_t side = 0; side < 2 && partners.back().crowd(); ++side) call(clear_effects, own_call, base, {memory.get(kEffectList), side});
        const uint32_t models = memory.get(memory.get(kBattle) + 0x34);
        for (size_t i = partners.size(); i--;) {  // the crowd first, it uses what the others have
            const Partner& partner = partners[i];
            if (partner.state != Partner::kLive) continue;
            const Pair pair(memory, int(i) + 2, -1);
            if (!partner.crowd()) {
                call(empty_effects, own_call, base, {partner.side});
            } else {
                call(release_character, own_call, base, {models, kCrowdModel + partner.side}), call(unlink, own_call, base, {models + 0x18, partner.model + 4});
            }
        }
        for (const auto& partner : partners) {
            if (partner.crowd()) continue;
            call(stop_sounds, own_call, base, {memory.get(partner.sound + 4)});
            if (partner.helper)
                for (const uint32_t list : {kActors, kActorsToo}) memory.set(owner + list + partner.slot * 4, partner.helper);
        }
        for (const uint32_t at : held) memory.set(at, 0);
        gone.swap(partners);
    }
    owner = 0, asked.clear();
    for (uint32_t* one : {&shown, &unshown})
        if (!held.empty()) GiveBack(own_call, base, std::exchange(*one, 0));
    held.clear(), eight = 0;
    if (few_jobs) change_jobs(memory, std::exchange(few_jobs, 0));
    work.empty(own_call, base), pictures.empty(own_call, base);
    for (uint32_t i = 0; i < 3 && lent; ++i) set_rows(memory, memory.get(memory.get(memory.get(loader_of(memory) + 0x78) + 0x10) + 4 + i * 4), kRows);
    lent = false;
    for (uint32_t i = 0; i < 2; ++i)
        if (commands[i]) memory.set(memory.get(kDrawing) + kCommands + i * 4, std::exchange(commands[i], 0));
    end_battle.game(ctx, base);
    for (const auto& partner : gone) {
        if (partner.crowd()) GiveBack(own_call, base, partner.model); else call(end_sound, own_call, base, {partner.sound, 1});
        call(end_fighter, own_call, base, {partner.fighter, 1}), call(end_computer, own_call, base, {partner.computer, 1});
        call(end_input, own_call, base, {partner.input, 0});  // or the game goes on reading a pad for it
        for (const uint32_t object : {partner.input, partner.camera, partner.display}) GiveBack(own_call, base, object);
        for (const uint32_t object : partner.tables)
            if (object) GiveBack(own_call, base, object);
    }
    for (size_t i = 0; i < 3; ++i)
        if (std::exchange(of_main[i], false)) call(free_memory, own_call, base, {memory.get(kMainHeap), memory.get(std::exchange(more[i], 0) - 4)});
}
Hook end_battle{0x8218DFF0, EndBattle};

// The game saves a replay: (menu, place). Its partners get a file of their own for that place.
uint64_t pads_of(const Memory& memory, uint32_t pads) {  // a number made of what both sides pressed
    constexpr uint32_t kPadsSize = 0x46510;
    uint64_t sum = 0xCBF29CE484222325;
    for (uint32_t i = 0; i < kPadsSize; ++i) sum = (sum ^ memory.base[pads + i]) * 0x100000001B3;
    return sum;
}
extern Hook save_replay;
void SaveReplay(PPCContext& __restrict ctx, uint8_t* base) {
    constexpr uint32_t kHead = 0x60, kPadsInFile = 0x1AE0;  // the file has the start of the setup, and then what was pressed
    const Memory memory{base};
    const uint32_t saved = memory.get(memory.get(ctx.r3.u32 + 48) + 4), place = ctx.r4.u32;
    const std::filesystem::path file = GetUltimateFile("replays") / (std::to_string(place + 1) + ".txt");
    std::error_code error;
    std::filesystem::remove(file, error);  // of the replay that was there before
    if (kept.mode > 1 && kept.seed == memory.get(saved + kHead + kSeed)) {
        std::filesystem::create_directories(file.parent_path(), error);
        std::ofstream out(file);
        kept.names = called;
        write(out, kept, pads_of(memory, saved + kPadsInFile));
        out.close();
        if (!out) REXLOG_WARN("the partners of this replay cannot be saved");
    }
    save_replay.game(ctx, base);
}
Hook save_replay{0x8211B6D8, SaveReplay};

Hook* const all[] = {&save_replay, &draw_item, &move_skeletons, &move_bodies, &use_effects, &use_files, &take_memory, &new_fighter, &new_part_1, &new_part_2, &new_part_3, &new_part_4, &new_input,
    &new_camera, &new_display, &new_sound, &new_computer, &load_character, &use_character, &change_character, &link, &unlink, &release_character, &clear_aside,
    &new_pool, &fight_again, &change_form, &change_form_too, &loading, &names_loading, &end_battle, &stop_sounds, &empty_effects, &end_input,
    &end_fighter, &end_sound, &end_computer, &free_memory, &method_821B5D88, &method_821B08F0, &method_821B5E98, &method_821B5ED0, &method_821B0928,
    &method_821B6000, &method_821B6038, &method_821B0640, &method_821B3F50, &method_821B4800, &method_821B6080, &method_821B6210, &method_821B63A0,
    &method_821B69D0, &method_821B72F8, &method_821B7348, &method_821B74E0, &method_821B7518, &method_821B80D8, &method_821B8688, &method_821B8AE0,
    &method_821B0798, &method_821B90A8, &method_821B0808, &begin, &begin_now, &list_forms, &clear_effects};

}  // namespace

bool tag_team::knows_replay(const Memory& memory) {
    static uint32_t looked = 0;  // for the files of this fight
    if (!replays(memory)) return looked = 0, false;
    const uint32_t setup = setup_of(memory), seed = memory.get(setup + kSeed);
    if (std::exchange(looked, seed) != seed) {
        const uint64_t pads = pads_of(memory, setup + 0x3500);
        std::error_code error;
        for (const auto& entry : std::filesystem::directory_iterator(GetUltimateFile("replays"), error)) {
            std::ifstream in(entry.path());
            if (auto found = read(in, seed, pads, kRoyale)) {
                kept = std::move(*found), called.merge(kept.names);
                break;
            }
        }
    }
    return kept.seed == seed;
}

// True when there is room for another character. The game also keeps the last form of each fighter: those go first. Who left has only such a one.
bool tag_team::room(const PPCContext& ctx, uint8_t* base) {
    const Memory memory{base};
    constexpr uint32_t kDrawn = 10;  // ticks after which a model is in no picture any more
    const uint32_t free = loader_of(memory) + kFree, needed = kPlaces + 1 - rows(memory);
    for (int id = 0; id < count() && memory.get(free) < needed; ++id) {
        if (memory.get(fighter_of(id) + kChange) & ~kAsks) continue;
        if (!there(id) && ticks - partners[size_t(id) - 2].left < kDrawn) continue;
        const Pair pair(memory, id, -1);
        const uint32_t last = side_setup(memory, uint32_t(id) & 1) + 0xE1C;
        if (int(memory.get(last)) < 0) continue;
        call(release_character, ctx, base, {memory.get(memory.get(kBattle) + 0x34), memory.get(last)});
        memory.set(last, ~0u), memory.set(last + 8, ~0u);
    }
    return memory.get(free) >= needed;
}

// A partner and its side's own fighter change places for good. The player, the camera and the display stay with the side.
void tag_team::change_places(const Memory& memory, int id) {
    uint8_t* const base = memory.base;
    const uint32_t side = uint32_t(id) & 1, fight = fight_of(memory);
    Partner& partner = partners[size_t(id) - 2];
    exchange(memory, partner);
    const bool crowd = partner.crowd();
    uint8_t* kept = partner.kept.data();
    const auto all = places(memory, side);  // not what only a crowd has
    for (size_t i = 0; i < all.size(); kept += all[i++].size)
        if (i == kInputPlace || i == kCameraPlace || i == kDisplayPlace || i == kComputerPlace) std::swap_ranges(kept, kept + all[i].size, base + all[i].at);
    std::swap(own[side], partner.fighter);
    if (crowd) {
        // The two also change their place in the team and the number of their model, for the crowd has only one of each.
        const auto swap_words = [&](uint32_t one, uint32_t other) { std::swap_ranges(base + one, base + one + 4, base + other); };
        const auto files_of = [&](uint32_t key) { return memory.get(loader_of(memory) + (key + 30) * 4); };
        const uint32_t models = memory.get(memory.get(kBattle) + 0x34) + 0x3C, setup = side_setup(memory, side) + 0xE18, place = kCrowdModel + side;
        size_t at = 0;
        for (size_t i = 0; i < kSetupPlace; ++i) at += all[i].size;
        auto* const old_setup = reinterpret_cast<uint32_t*>(partner.kept.data() + at + 0x98);
        const uint32_t old_place = __builtin_bswap32(old_setup[0]), files = files_of(memory.get(setup + 8)), old_files = files_of(__builtin_bswap32(old_setup[2]));
        uint8_t* const end = partner.kept.data() + partner.kept.size();
        const uint32_t record = member_record(memory, side, memory.get(partner.fighter + 0x1C)), crowds = member_record(memory, side, kCrowdMember);
        std::swap_ranges(base + record, base + record + kMemberSize, base + crowds), std::swap_ranges(end - 8 - kMemberSize, end - 8, base + crowds);
        const uint32_t choice = choice_of(memory, side, memory.get(partner.fighter + 0x1C)), crowds_choice = choice_of(memory, side, kCrowdMember);
        std::swap_ranges(base + choice, base + choice + kChosenSize, base + crowds_choice), std::swap_ranges(end - 8 - kMemberSize - kChosenSize, end - 8 - kMemberSize, base + crowds_choice);
        swap_words(own[side] + 0x1C, partner.fighter + 0x1C);
        const uint32_t model = memory.get(models + place * 4), old_model = memory.get(models + old_place * 4);
        std::swap_ranges(end - 8, end - 4, base + models + place * 4);
        *reinterpret_cast<uint32_t*>(end - 8) = __builtin_bswap32(old_model), memory.set(models + old_place * 4, model);
        memory.set(model + 0x1C, old_place), memory.set(old_model + 0x1C, place);
        const uint32_t shown = memory.get(files + 0x8C + place * 4), old_shown = memory.get(old_files + 0x8C + old_place * 4);
        memory.set(files + 0x8C + place * 4, 0), memory.set(old_files + 0x8C + old_place * 4, 0), memory.set(files + 0x8C + old_place * 4, shown);
        *reinterpret_cast<uint32_t*>(end - 4) = __builtin_bswap32(old_shown);
        memory.set(setup, old_place), old_setup[0] = __builtin_bswap32(place);
        partner.user = old_files + 0x8C + place * 4, partner.model = old_model;
    } else {
        for (const uint32_t list : {kActors, kActorsToo}) memory.set(fight + list + partner.slot * 4, partner.fighter);
    }
    partner.member = memory.get(partner.fighter + 0x1C);
    std::swap(target[side], target[id]), wanted[side] = target[side], std::swap(names[side], names[id]);
    for (int other = int(side) ^ 1; other < count(); other += 2)
        if (target[other] == int(side)) target[other] = id;
        else if (target[other] == id) target[other] = int(side);
}

Duel::Duel(const Memory& memory, uint32_t fighter) : memory_(memory) {
    const int id = partners.empty() ? -1 : id_of(fighter);
    on_ = id >= 0;
    if (!on_) return;
    std::copy_n(in_place, 2, before_);
    put(memory, uint32_t(id) & 1, std::max(id - 2, -1)), put(memory, ~uint32_t(id) & 1, std::max(target[id] - 2, -1));
}
Duel::Duel(const Memory& memory) : memory_(memory), on_(!partners.empty()) {
    std::copy_n(in_place, 2, before_);
    for (uint32_t side = 0; on_ && side < 2; ++side) put(memory, side, -1);
}
Duel::~Duel() {
    if (on_)
        for (uint32_t side = 0; side < 2; ++side) put(memory_, side, before_[side]);
}
static_assert(kMostFighters == kMost);
uint32_t InPlace(uint32_t side) { return in_place[side] < 0 ? side : uint32_t(in_place[side]) + 2; }
bool FightsOther(uint32_t side) { return partners.empty() || target[InPlace(side)] == int(InPlace(side ^ 1)); }
uint32_t CameraFighter(const Memory& memory, uint32_t camera) {
    for (const auto& partner : partners)
        if (partner.camera == camera) return partner.fighter;
    const uint32_t side = memory.get(camera);
    return side < 2 ? own[side] : 0;
}
bool KeepNames(const Memory& memory, uint32_t object, uint32_t entry) {
    const uint32_t side = memory.get(entry + 0xD0);
    if (side > 1) return false;  // the sides' own fighters are here before there are partners
    auto& now = names[size_t(in_place[side] < 0 ? int(side) : in_place[side] + 2)];
    now[0] = object, now[1] = entry;
    return in_place[side] >= 0;
}
void NameFighter(uint32_t character, std::string name) { called[character] = std::move(name); }

uint32_t CrowdMemory(const PPCContext& ctx, uint8_t* base, uint32_t size) {
    const Memory memory{base};
    const uint32_t block = for_crowd ? work.take(ctx, base, memory.get(0x8264C558), size, 16) : 0;
    return block ? memory.get(block + 16) : 0;
}

std::span<Hook* const> TagTeamHooks() { return all; }
