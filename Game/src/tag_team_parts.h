#pragma once
// What the two files of Tag Team share: who takes part, and how a fighter and all that belongs to it gets into the place of its side.
#include <algorithm>
#include <array>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "hook.h"
#include "pc_menu.h"
#include "tag_team.h"
#include "tag_team_replay.h"

namespace tag_team {

constexpr uint32_t kBattle = 0x8264C31C, kSetup = 0x8264C384, kEffects = 0x8264C36C, kEffectList = 0x8264C37C, kThinking = 0x8264C38C, kMainHeap = 0x8264C554, kFlags = 0x8264C320;
constexpr uint32_t kActors = 0x485C, kActorsToo = 0x487C, kInputs = 0x489C, kCameras = 0x48A4, kDisplays = 0x48AC, kRecords = 0x48B4, kSounds = 0x48BC, kMembers = 0x4924;
constexpr uint32_t kBlock = 0x8EC, kSideSize = 0xB85C, kMemberSize = 0x24DC, kEntry = 0x11C;
constexpr uint32_t kChange = 0x208, kAsks = 2;  // the step in which a fighter changes its form, and the one that asks for the files
constexpr uint32_t kRoyaleTeam = 2, kCrowdMember = 4, kCrowdModel = 10, kHeld = 9, kModelSize = 0x44, kSeenSize = 0xB14, kAlpha = 0x270, kShown = 0xB10;  // the crowd's place in its team and, with the side, among the twelve models
constexpr uint32_t kChosenSize = 0x98, kFighterSize = 0x1B20, kInputSize = 0x934, kCameraSize = 0x2B0, kDisplaySize = 0xE8, kRecordSize = 0x110, kThinkingSize = 0x68;

inline uint8_t& base_byte(const Memory& memory, uint32_t at) { return memory.base[at]; }
inline uint32_t fight_of(const Memory& memory) { return memory.get(kBattle) ? memory.get(memory.get(kBattle) + 0x3C) : 0; }
inline uint32_t setup_of(const Memory& memory) { return memory.get(kSetup) ? memory.get(memory.get(kSetup)) : 0; }
inline uint32_t side_setup(const Memory& memory, uint32_t side) { return setup_of(memory) + side * 0xBE8; }
inline uint32_t member_record(const Memory& memory, uint32_t side, uint32_t member) { return fight_of(memory) + kMembers + side * kSideSize + member * kMemberSize; }

inline uint32_t choice_of(const Memory& memory, uint32_t side, uint32_t member) { return side_setup(memory, side) + 0x2B4 + member * kChosenSize; }  // the character

struct Partner {
    uint32_t side, member, slot;  // slot: its place among the game's eight actors
    uint32_t helper = 0;          // who has that place without Tag Team
    enum { kNone, kLoading, kLive, kAbsent } state = kNone;  // absent: its team is smaller than the other one
    bool waits = false;           // its side's own fighter begins to fuse with it: nobody hits it meanwhile, and it does nothing new
    uint32_t left = 0;            // when it left the fight to fuse, in ticks
    uint32_t fighter = 0, input = 0, camera = 0, display = 0, sound = 0, computer = 0, key = 0;
    std::array<uint32_t, 5> tables{};  // its own places for the effects of its character
    std::vector<uint8_t> kept;         // what is not in place now: the partner's, or the side's own while the partner is in place
    std::array<uint8_t, kThinkingSize> thinking{};
    // Of a crowd only: the member it is a copy of, its model, its actor block, and the place of its model among those of its files.
    int like = -1;
    uint32_t model = 0, user = 0;
    std::vector<uint8_t> block{};
    bool crowd() const { return like >= 0; }
};
inline std::vector<Partner> partners;
inline uint32_t members = 1;  // of the larger team in the fight, without the crowd
inline std::vector<uint32_t> held;  // what keeps the files of the crowd
inline uint32_t shown = 0, unshown = 0;  // two that stand for the crowd as it is drawn: one is there, the other is not
inline std::vector<uint32_t> asked;  // files of the partners to come
inline int in_place[2] = {-1, -1};  // which partner stands in the place of its side
inline uint32_t owner = 0;          // the fight they belong to
inline uint32_t own[2] = {}, first[2] = {};  // the sides' own fighters, now and at the start

// All fighters have a number: 0 and 1 are the sides' own ones, partner i is i + 2. The odd ones are on side 1.
constexpr int kMost = 2 * kRoyale;
inline int target[kMost], wanted[2] = {-1, -1};  // whom each one fights, and whom the players chose
inline uint32_t arrows[2];                       // left and right as the players hold them
inline Kept kept;                                // of the last fight, or of the replay that is shown
constexpr uint32_t kSeed = 0xC;  // in the setup: another one for each fight
inline bool replays(const Memory& memory) { return memory.get(memory.get(kFlags) + 0x2C) & 8; }
bool knows_replay(const Memory& memory);  // what is shown is the fight in kept
inline std::map<uint32_t, std::string> called;   // the characters' names
inline std::array<uint32_t, 2> names[kMost];                 // what shows the name, picture and attacks of each one
inline bool falls[2] = {};                       // the side's own fighter lies there beaten, a partner takes its place

// Everything of a side that belongs to its fighter.
struct Place {
    uint32_t at, size;
};
constexpr size_t kInputPlace = 3, kCameraPlace = 4, kDisplayPlace = 5, kSetupPlace = 8, kComputerPlace = 9, kModelPlace = 10;
inline std::vector<Place> places(const Memory& memory, uint32_t side, const Partner* crowd = nullptr) {
    const uint32_t battle = memory.get(kBattle), fight = fight_of(memory), effects = memory.get(kEffects), four = side * 4, count = memory.get(effects + 8);
    std::vector<Place> all{{0x826497E0 + side * 12, 12}, {fight + kActors + four, 4}, {fight + kActorsToo + four, 4}, {fight + kInputs + four, 4}, {fight + kCameras + four, 4}, {fight + kDisplays + four, 4},
        {fight + kSounds + four, 4}, {memory.get(fight + kRecords + four), kRecordSize}, {side_setup(memory, side) + 0xD80, 0xA8}, {memory.get(memory.get(battle + 0x48) + 8) + four, 4},
        {memory.get(memory.get(battle + 0x4C) + 4 + four) + 0x2C, 4}, {memory.get(effects + 4) + count * four, count * 4}, {memory.get(effects + 0xCC) + side * 36, 36}, {memory.get(effects + 0x100) + four, 4}};
    // All of a crowd are the same member of their team, and have the same model number: what goes with these is their own too.
    if (crowd) all.insert(all.end(), {{choice_of(memory, side, kCrowdMember), kChosenSize}, {member_record(memory, side, kCrowdMember), kMemberSize}, {memory.get(battle + 0x34) + 0x3C + (kCrowdModel + side) * 4, 4}, {crowd->user, 4}});
    return all;
}

inline void exchange(const Memory& memory, Partner& partner) {
    uint8_t* kept = partner.kept.data();
    for (const auto& [at, size] : places(memory, partner.side, partner.crowd() ? &partner : nullptr)) std::swap_ranges(kept, kept + size, memory.base + at), kept += size;
    uint8_t* const blocks = memory.base + fight_of(memory) + 4;
    std::swap_ranges(blocks + partner.side * kBlock, blocks + (partner.side + 1) * kBlock, partner.crowd() ? partner.block.data() : blocks + partner.slot * kBlock);
}

inline void put(const Memory& memory, uint32_t side, int partner) {
    if (in_place[side] == partner) return;
    if (in_place[side] >= 0) exchange(memory, partners[size_t(in_place[side])]);
    if (partner >= 0) exchange(memory, partners[size_t(partner)]);
    in_place[side] = partner;
}

inline int count() { return int(partners.size()) + 2; }
inline uint32_t fighter_of(int id) { return id < 2 ? own[id] : partners[size_t(id) - 2].fighter; }
inline int id_of(uint32_t fighter) {
    for (int id = 0; id < count(); ++id)
        if (fighter_of(id) == fighter) return id;
    return -1;
}
inline bool there(int id) { return id >= 0 && (id < 2 || partners[size_t(id) - 2].state == Partner::kLive); }
inline const uint8_t* record_of(const Memory& memory, int id) {
    const uint32_t side = uint32_t(id) & 1;
    if (id > 1 && in_place[side] != id - 2)
        if (const Partner& partner = partners[size_t(id) - 2]; partner.crowd()) return partner.kept.data() + partner.kept.size() - 8 - kMemberSize;
    return memory.base + member_record(memory, side, memory.get(fighter_of(id) + 0x1C));
}
inline int health_of(const Memory& memory, int id) { return int(__builtin_bswap32(*reinterpret_cast<const uint32_t*>(record_of(memory, id) + 0x2C))); }
inline bool stands(const Memory& memory, int id) { return there(id) && (id < 2 || !partners[size_t(id) - 2].waits) && health_of(memory, id) > 0 && !(record_of(memory, id)[0x3D] & 2); }
inline uint32_t action_of(const Memory& memory, int id) { return memory.get(fighter_of(id) + 0xB90); }
inline bool fuses(const Memory& memory, int id) { return action_of(memory, id) - 0x9E < 7; }
inline bool begins_to_fuse(const Memory& memory, int id) { return action_of(memory, id) - 0x9E < 5; }  // a pose in which it can still be hit
inline bool in_scene(const Memory& memory, int id) { return action_of(memory, id) - 0xA9 < 2; }  // an attack with its own cameras, or the one it hits

// Puts two fighters into the places of their sides, for the game to see one against one. The next two can follow without a way back in between.
struct Pair {
    explicit Pair(const Memory& memory) : memory(memory) { std::copy_n(in_place, 2, before); }
    Pair(const Memory& memory, int one, int other) : Pair(memory) { next(one, other); }
    void next(int one, int other) {
        put(memory, uint32_t(one) & 1, std::max(one - 2, -1));
        put(memory, ~uint32_t(one) & 1, other >= 0 ? std::max(other - 2, -1) : before[~one & 1]);  // without an opponent: who was there
    }
    ~Pair() {
        for (uint32_t side = 0; side < 2; ++side) put(memory, side, before[side]);
    }
    const Memory memory;
    int before[2];
};

// A hundred fighters are too much work for each tick. Those of a crowd who are not among the nearest ones act and move in every fourth tick, as in the original
// port. It only depends on the fight, for a replay to be the same. Two who fight each other act together.
// shortcut: they are slower than the others then, count what a fast processor has left if somebody wants them all
constexpr int kNear = 10, kTurns = 4;
inline std::array<bool, kMost> acts;
inline std::vector<int> crowd_by_distance;  // the nearest first

// All partners from a number on, those who fight each other one after the other: to put them in place is a good part of the work.
template <typename Work>
inline void in_pairs(int from, Work work) {
    std::array<bool, kMost> done{};
    for (int id = from; id < count(); ++id) {
        if (std::exchange(done[size_t(id)], true)) continue;
        work(id);
        if (const int other = target[id]; other >= from && target[other] == id && !std::exchange(done[size_t(other)], true)) work(other);
    }
}

template <typename Work>
inline void for_partners(const Memory& memory, Work work, bool only_acting = false) {
    Pair pair(memory);
    in_pairs(2, [&](int id) {
        Partner& partner = partners[size_t(id) - 2];
        if (partner.state != Partner::kLive || (only_acting && !acts[size_t(id)])) return;
        pair.next(id, target[id]);
        work(partner);
    });
}

inline uint32_t ticks = 0;    // of all fights
inline bool rounds = false;  // the game lets all eight actors do one thing after the other
bool room(const PPCContext& ctx, uint8_t* base);          // for the files of another character
void change_places(const Memory& memory, int id);         // a partner takes the place of its side's own fighter for good
std::span<Hook* const> FightHooks();

}  // namespace tag_team
