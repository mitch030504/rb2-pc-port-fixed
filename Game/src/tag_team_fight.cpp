// Tag Team during the fight: who acts, whom each one fights, and what is seen and heard of the partners.
#include "tag_team_parts.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "pad.h"
#include "pc_menu.h"
#include "photo_mode.h"
#include "world_draw.h"

using namespace tag_team;

namespace {

// Functions of the game.
extern Hook update_camera;
Hook reset_computer{0x82258448, nullptr}, follow_camera{0x8219F450, nullptr}, finish_camera{0x821A0C08, nullptr}, update_record{0x821AD720, nullptr}, reset_values{0x821FC408, nullptr}, check_values{0x821FCAF8, nullptr}, end_values{0x821FCDA8, nullptr}, fighter_speed{0x82190228, nullptr}, fighter_voice{0x821906A0, nullptr}, update_sound{0x82205000, nullptr}, update_voice{0x82205138, nullptr}, finish_sound{0x82205A98, nullptr}, link{0x82131200, nullptr}, begin{0x821B0790, nullptr};
// A fighter plays an attack: (which one). Some call helpers, who stand in places of the game's eight actors and need the files of a character. Where the
// partners have taken those, such an attack ends at once, or it would wait for the helpers for ever.
Hook count_helpers{0x821D0FF0, nullptr}, end_attack{0x821C71B8, nullptr};
extern Hook play_attack;
void PlayAttack(PPCContext& __restrict ctx, uint8_t* base) {
    constexpr uint32_t kAttack = 0xD40, kStep = 8, kOwner = 0x18, kDone = 0x24, kState = 0x1C, kNeedsHelpers = 0x800000, kHelpersCame = 0x400000, kOthersStop = 0x80;
    const Memory memory{base};
    const uint32_t attack = ctx.r3.u32, fighter = attack - kAttack, step = memory.get(attack + kStep), side = memory.get(fighter + 0x18);
    const bool calls = !partners.empty() && int(memory.get(attack + kOwner)) >= 0 && step && (memory.get(step + 0x4C) & kNeedsHelpers) && !(memory.get(attack + kDone) & kHelpersCame) && !memory.get(memory.get(attack + kState) + 0x58);
    if (!calls) return play_attack.game(ctx, base);
    const PPCContext own_call = ctx;
    const uint32_t helper = memory.get(fight_of(memory) + kActorsToo + (side + 2) * 4);
    const bool busy = (base_byte(memory, helper + kShown) & 1) || memory.get(helper + kChange);
    if (!partners.back().crowd() && !busy && call(count_helpers, own_call, base, {attack}) <= 4 - members && room(own_call, base)) return play_attack.game(ctx, base);
    call(begin, own_call, base, {fighter, 0, 0}), call(end_attack, own_call, base, {attack});
    const uint32_t flags = memory.get(kFlags) + 0x34;
    memory.set(flags, memory.get(flags) & ~kOthersStop);
}
Hook play_attack{0x821CAD30, PlayAttack};

// The reset of an actor: (fighter). It would take the model away from the side's own fighter, which has the same number.
extern Hook reset_actor;
void ResetActor(PPCContext& __restrict ctx, uint8_t* base) {
    if (id_of(ctx.r3.u32) < 2) reset_actor.game(ctx, base);
}
Hook reset_actor{0x821D1378, ResetActor};

// Whom it faces when there is nobody else: the one with its own number, or the other side's own fighter if that one is not there.
int opposite(int id) { return there(id ^ 1) ? id ^ 1 : (id & 1) ^ 1; }

uint32_t before_fight = 0;  // ticks since all stood at the start: for a replay to begin like its fight

// To the place where the fight starts: (fight, actor).
extern Hook to_start;
void ToStart(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t fight = ctx.r3.u32, actor = ctx.r4.u32;
    if (actor < 2 || id_of(memory.get(fight + kActorsToo + actor * 4)) < 2) to_start.game(ctx, base);
    if (actor != 7 || partners.empty()) return;
    for (int id = 0; id < count(); ++id) target[id] = opposite(id);
    wanted[0] = wanted[1] = -1, falls[0] = falls[1] = false, before_fight = 0;
    const Vec from = get_vec(memory, memory.get(fight + kActors) + 0x30), to = get_vec(memory, memory.get(fight + kActors + 4) + 0x30);
    const float across = to.x - from.x, along = to.z - from.z, distance = std::max(std::hypot(across, along), 0.01f) / 4.0f;
    for_partners(memory, [&](Partner& partner) {
        call(to_start, ctx, base, {fight, partner.side});
        call(reset_computer, ctx, base, {partner.computer, partner.side});
        const uint32_t fighter = partner.fighter;
        if (partner.crowd()) std::copy_n(base + member_record(memory, partner.side, uint32_t(partner.like)), kMemberSize, base + member_record(memory, partner.side, kCrowdMember));
        memory.set(fighter + 0x1C, partner.member), memory.set(fighter + 0x24, memory.get(member_record(memory, partner.side, partner.member)));
        // A crowd stands behind the team, in rows of eight.
        const int place = int(&partner - partners.data()) / 2 - int(members - 1);
        const float aside = partner.crowd() ? float(place % 8) - 3.5f : partner.member == 1 ? 1 : -1, behind = partner.crowd() ? (partner.side ? 1.f : -1.f) * float(place / 8 + 1) : 0;
        for (const uint32_t at : {0x30u, 0x110u})
            set_float(memory, fighter + at, get_float(memory, fighter + at) - along / distance * aside + across / distance * behind), set_float(memory, fighter + at + 8, get_float(memory, fighter + at + 8) + across / distance * aside + along / distance * behind);
    });
}
Hook to_start{0x821967B8, ToStart};

// The models at the start: (fight).
extern Hook models_to_start;
void ModelsToStart(PPCContext& __restrict ctx, uint8_t* base) {
    const uint32_t fight = ctx.r3.u32;
    models_to_start.game(ctx, base);
    for_partners(Memory{base}, [&](Partner&) { call(models_to_start, ctx, base, {fight}); });
}
Hook models_to_start{0x82195058, ModelsToStart};

// What the skills make of the fighters: ().
extern Hook values_to_start;
void ValuesToStart(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    values_to_start.game(ctx, base);
    for_partners(memory, [&](Partner& partner) {
        call(values_to_start, ctx, base, {}), call(reset_values, ctx, base, {partner.side, 3});
        call(check_values, ctx, base, {partner.side, partner.member}), call(end_values, ctx, base, {partner.side, partner.member});
        // With as much health as the others, a crowd would never be beaten in time.
        constexpr uint32_t kFull = 0x28, kNow = 0x2C, kPart = 8;
        for (const uint32_t at : {kFull, kNow})
            if (partner.crowd()) memory.set(member_record(memory, partner.side, kCrowdMember) + at, memory.get(member_record(memory, partner.side, uint32_t(partner.like)) + kFull) / kPart);
    });
}
Hook values_to_start{0x821FBA90, ValuesToStart};

constexpr uint32_t kPicture = 0x8264C35C;  // of the fight, counted

void choose_targets(const Memory& memory) {
    for (int id = 0; id < count(); ++id) {
        if (!there(target[id])) target[id] = opposite(id);  // it has no model, also for one who lies there beaten
        if (!stands(memory, id) || in_scene(memory, id)) continue;
        constexpr uint32_t kHurt = 0x25;  // the first action of one that is hit
        if (id < 2 && wanted[id] >= 0 && action_of(memory, id) < kHurt && stands(memory, wanted[id])) target[id] = wanted[id];
        if (stands(memory, target[id])) continue;
        float best = 1e9f;
        target[id] = opposite(id);
        for (int other = (id & 1) ^ 1; other < count(); other += 2) {
            if (!stands(memory, other)) continue;
            const Vec from = get_vec(memory, fighter_of(id) + 0x30), to = get_vec(memory, fighter_of(other) + 0x30);
            float distance = std::hypot(to.x - from.x, to.y - from.y, to.z - from.z);
            for (int friends = id & 1; friends < count(); friends += 2)
                if (friends != id && target[friends] == other && stands(memory, friends)) distance += 1000;  // each one its own enemy, while there are enough
            if (distance < best) best = distance, target[id] = other;
        }
        if (id < 2) wanted[id] = target[id];
    }
}

void choose_acting(const Memory& memory) {
    acts.fill(true), crowd_by_distance.clear();
    if (!partners.back().crowd()) return;
    std::array<float, kMost> distance{};
    for (int id = 2; id < count(); ++id) {
        if (!partners[size_t(id) - 2].crowd()) continue;
        const Vec at = get_vec(memory, fighter_of(id) + 0x30);
        const auto from = [&](int side) { const Vec to = get_vec(memory, fighter_of(side) + 0x30); return std::hypot(to.x - at.x, to.y - at.y, to.z - at.z); };
        const bool with_player = target[id] < 2 || target[0] == id || target[1] == id;
        distance[size_t(id)] = with_player ? 0 : std::min(from(0), from(1)), crowd_by_distance.push_back(id);
    }
    std::ranges::sort(crowd_by_distance, {}, [&](int id) { return std::pair(distance[size_t(id)], id); });
    const uint32_t picture = memory.get(kPicture), now = picture ? picture : ++before_fight;
    const auto turn = [&](int id) { return int(now % kTurns) == (target[target[id]] == id ? std::min(id, target[id]) : id) / 2 % kTurns; };
    for (size_t i = kNear; i < crowd_by_distance.size(); ++i) acts[size_t(crowd_by_distance[i])] = turn(crowd_by_distance[i]);
}

// Works for each fighter alone, or for both of a side's own ones if they fight each other.
template <typename Work>
void one_by_one(const Memory& memory, Work work) {
    const bool both = target[0] == 1 && target[1] == 0;
    if (both) work(-1, nullptr);
    Pair pair(memory);
    in_pairs(both ? 2 : 0, [&](int id) {
        if (!there(id) || !acts[size_t(id)]) return;
        pair.next(id, target[id]);
        work(id, &partners[size_t(id < 2 ? id : id - 2)]);  // a side's own fighter borrows from the first partner of its side
    });
}

// The computer's players think: (players).
extern Hook think;
void Think(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t computer = ctx.r3.u32;
    if (partners.empty()) return think.game(ctx, base);
    one_by_one(memory, [&](int id, Partner* partner) {
        if (id < 0) return void(call(think, ctx, base, {computer}));
        if (id > 1 && partner->waits) return;
        const uint32_t shared = memory.get(kThinking), side = uint32_t(id) & 1, other = memory.get(computer + 8) + (1 - side) * 4, before = memory.get(other), thoughts = memory.get(computer + 4);
        const auto change = [&] { if (id > 1) std::swap_ranges(partner->thinking.begin(), partner->thinking.end(), base + shared); };
        change();
        if (id > 1) memory.set(memory.get(memory.get(partner->computer + 8) + side * 4) + 0x18, !(memory.get(memory.get(kFlags) + 0x2C) & 6));  // it decides once the fight runs
        memory.set(other, memory.get(memory.get(partner->computer + 8) + (1 - side) * 4));
        if (id > 1) memory.set(computer + 4, memory.get(partner->computer + 4));
        call(think, ctx, base, {computer});
        memory.set(other, before), memory.set(computer + 4, thoughts);
        change();
    });
}
Hook think{0x82258520, Think};

// The player of a side goes to the next opponent with left or right of the D-pad, which the game then does not see. In the menu of forms they turn its pages.
bool in_menu[2] = {};
void change_target(const Memory& memory, uint32_t side) {
    const uint32_t input = memory.get(fight_of(memory) + kInputs + side * 4), pressed = input + 0x20, picture = memory.get(kPicture);
    if (const auto it = kept.chosen[side].find(picture); replays(memory) && it != kept.chosen[side].end() && it->second < count()) wanted[side] = it->second;
    if (memory.get(input + 0x2D4) != 1 || in_menu[side]) return;
    const uint32_t held = memory.get(pressed) & (pad::kLeft | pad::kRight), fresh = held & ~std::exchange(arrows[side], held);
    memory.set(pressed, memory.get(pressed) & ~held);
    const int team = count() / 2;
    for (int i = 1; fresh && i < team; ++i) {
        const int next = (target[side] / 2 + (fresh & pad::kRight ? i : team - i)) % team * 2 + int(side ^ 1);
        if (stands(memory, next)) return void(kept.chosen[side][picture] = wanted[side] = next);
    }
}

// The names and the health of all who are not in the game's own display.
void show_team(const Memory& memory) {
    if ((memory.get(memory.get(kFlags) + 0x2C) & 2) || PhotoHidesHud()) return;  // a scene, or no bars at all
    std::vector<TeamMember> team;
    for (int id = 2; id < count(); ++id) {
        if (partners[size_t(id) - 2].crowd()) break;
        if (!there(id)) continue;  // it fused
        const uint32_t side = uint32_t(id) & 1, member = memory.get(fighter_of(id) + 0x1C), record = member_record(memory, side, member);
        const auto name = called.find(memory.get(choice_of(memory, side, member) + 4));
        team.push_back({name == called.end() ? "Partner" : name->second, float(memory.get(record + 0x2C)) / float(std::max(memory.get(record + 0x28), 1u)), side == 1, target[side ^ 1] == id});
    }
    if (partners.back().crowd())
        for (int side = 0; side < 2; ++side) {
            int left = 0;
            for (int id = side; id < count(); id += 2) left += stands(memory, id);
            team.push_back({std::to_string(left) + " of " + std::to_string(count() / 2), float(left) / float(count() / 2), side == 1, false});
        }
    ShowTeam(std::move(team));
}

// A side's own fighter fuses: its mate is made anew for that, by the game. The one that fought beside it goes, once nothing can stop the fusion any more.
void leave(const PPCContext& ctx, const Memory& memory, int id);
void fuse(const PPCContext& ctx, const Memory& memory) {
    constexpr uint32_t kMateOf = 156, kChoice = 172;
    for (uint32_t side = 0; side < 2; ++side) {
        for (auto& partner : partners)
            if (partner.side == side) partner.waits = false;
        if (!fuses(memory, int(side))) continue;
        const uint32_t list = memory.get(fight_of(memory) + kDisplays + side * 4), mate = memory.get(list + kMateOf + memory.get(list + kChoice) % 4 * 4);
        for (int id = int(side) + 2; id < count(); id += 2)
            if (Partner& partner = partners[size_t(id) - 2]; !there(id) || partner.member != mate) continue;
            else if (begins_to_fuse(memory, int(side))) partner.waits = true;
            else leave(ctx, memory, id);
    }
}

// What each side presses becomes commands: (fight). The first work of a frame.
extern Hook read_inputs;
void ReadInputs(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t fight = ctx.r3.u32;
    if (partners.empty()) return read_inputs.game(ctx, base);
    for (uint32_t side = 0; side < 2; ++side)
        for (uint32_t member = members; member < 5; ++member) base_byte(memory, member_record(memory, side, member) + 0x3D) &= 0xFE;  // the others stay out
    // The judge only sees the team. One more member of it stands as long as someone of the crowd does.
    if (partners.back().crowd())
        for (int side = 0; side < 2; ++side) {
            const uint32_t record = member_record(memory, uint32_t(side), kCrowdMember);
            bool left = false;
            for (int id = side + int(members) * 2; id < count(); id += 2) left = left || stands(memory, id);
            memory.set(record + 0x2C, left), base_byte(memory, record + 0x3D) = left ? 1 : 3;
        }
    for (uint32_t side = 0; side < 2; ++side)
        if (std::exchange(falls[side], false))
            for (int id = int(side) + 2; id < count(); id += 2)
                if (stands(memory, id)) {
                    change_places(memory, id);
                    if (names[side][0]) ShowNames(ctx, base, names[side][0], names[side][1]);
                    break;
                }
    ++ticks, fuse(ctx, memory);
    const uint32_t picture = memory.get(kPicture);
    const bool again = replays(memory);
    if (!picture && !again) kept = {.seed = memory.get(setup_of(memory) + kSeed), .mode = TagTeam()};
    kept.pressed.resize(std::max(kept.pressed.size(), size_t(count())));
    for (uint32_t side = 0; side < 2; ++side) change_target(memory, side);
    choose_targets(memory), choose_acting(memory), show_team(memory);
    one_by_one(memory, [&](int id, Partner*) {
        if (id < 0) return void(call(read_inputs, ctx, base, {fight}));
        const uint32_t other = fight + kInputs + (1 - (uint32_t(id) & 1)) * 4, before = memory.get(other);
        // The game keeps what each side presses for the replay, and reads it there. A partner only borrows that place.
        uint8_t* const place = base + setup_of(memory) + 0x3500 + ((uint32_t(id) & 1) * 0x4651 + std::min(picture, kMostPictures)) * 8;
        const bool partner = id > 1 && picture < kMostPictures;
        uint64_t of_side, own = 0;
        std::memcpy(&of_side, place, 8);
        std::vector<uint64_t>& pressed = kept.pressed[size_t(id)];
        if (partner && again) {
            if (picture < pressed.size()) own = pressed[picture];
            std::memcpy(place, &own, 8);
        }
        constexpr uint32_t kComputer = 2, kReplay = 3;
        if (id > 1) memory.set(memory.get(fight + kInputs + (uint32_t(id) & 1) * 4) + 0x2D4, again && !pressed.empty() ? kReplay : kComputer);
        memory.set(other, 0);
        call(read_inputs, ctx, base, {fight});
        memory.set(other, before);
        if (partner && !again) {
            pressed.resize(picture + 1, pressed.empty() ? 0 : pressed.back());  // one of a crowd does not act in every picture
            std::memcpy(&pressed[picture], place, 8);
        }
        if (partner) std::memcpy(place, &of_side, 8);
    });
}
Hook read_inputs{0x82196BE0, ReadInputs};

// Who hits whom: (a fighter of each side). A blow lands on the target of the one who strikes, and that one turns to who hit it.
extern Hook find_hits;
void FindHits(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    if (partners.empty()) return find_hits.game(ctx, base);
    constexpr uint32_t kSeeks = 0xC38, kNothing = 0x25;
    for (int id = 0; id < count(); ++id) {
        const int other = target[id];
        if (!acts[size_t(id)] || !stands(memory, id) || !there(other)) continue;
        const bool both = target[other] == id;
        if (both && (id & 1)) continue;
        const Pair pair(memory, id, other);
        const uint32_t one = fighter_of(id), two = fighter_of(other), seeks = memory.get(two + kSeeks);
        if (!both) memory.set(two + kSeeks, 0);
        PPCContext own_ctx = ctx;
        own_ctx.r3.u64 = id & 1 ? two : one, own_ctx.r4.u64 = id & 1 ? one : two;
        find_hits.game(own_ctx, base);
        if (!both && !memory.get(two + kSeeks)) memory.set(two + kSeeks, seeks);
        if (!both && !in_scene(memory, other) && memory.get(one + 0x15C0 + memory.get(one + 0x1680) * 0x60 + 8) != kNothing) target[other] = id;
    }
}
Hook find_hits{0x821BEA50, FindHits};

// Two rush at each other: (a fighter of each side).
extern Hook find_clash;
void FindClash(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    if (partners.empty()) return find_clash.game(ctx, base);
    for (int id = 0; id < count(); id += 2) {
        const int other = target[id];
        if (!acts[size_t(id)] || !stands(memory, id) || !stands(memory, other) || target[other] != id) continue;
        const Pair pair(memory, id, other);
        call(find_clash, ctx, base, {fighter_of(id), fighter_of(other)});
    }
}
Hook find_clash{0x821C0090, FindClash};

// Whether another member of the team can come in: (its first record). A beaten fighter asks it while it lies there. All are in already.
extern Hook others_left;
void OthersLeft(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t side = (ctx.r3.u32 - fight_of(memory) - kMembers) / kSideSize;
    if (partners.empty() || side > 1) return others_left.game(ctx, base);
    ctx.r3.u64 = 0;
    for (int id = int(side); id < count(); id += 2)
        if (stands(memory, id)) memory.set(memory.get(fight_of(memory) + kActors + side * 4) + 0x10C8, 1000), falls[side] = falls[side] || in_place[side] < 0;  // it stays down
}
Hook others_left{0x821DEA50, OthersLeft};

// The menu of forms and fusions, and of members to change to: (display).
extern Hook find_display;
Hook find_display{0x82193788, nullptr};
extern Hook form_menu;
void FormMenu(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t side = memory.get(ctx.r3.u32);
    if (partners.empty() || side > 1) return form_menu.game(ctx, base);
    in_menu[side] = base_byte(memory, ctx.r3.u32 + 4) & 8;
    const PPCContext own_call = ctx;
    if (const uint32_t display = call(find_display, own_call, base, {})) {
        // Its pages: who else could come in, forms, fusions. It never turns to an empty one, and all are in already.
        const uint32_t menu = memory.get(display + 0x44 + side * 4), page = menu + 0x1D18, others = menu + 0x1D20;
        for (uint32_t i = 0; i < 4; ++i) memory.set(others + i * 4, ~0u);
        if (!memory.get(page)) memory.set(page, 1);
    }
    form_menu.game(ctx, base);
}
Hook form_menu{0x821AEC70, FormMenu};

// A camera moves: (camera).
void UpdateCamera(PPCContext& __restrict ctx, uint8_t* base) {
    const Duel duel(Memory{base}, CameraFighter(Memory{base}, ctx.r3.u32));
    update_camera.game(ctx, base);
}
Hook update_camera{0x821A1188, UpdateCamera};

extern Hook act;
void Act(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t fight = ctx.r3.u32;
    for_partners(memory, [&](Partner& partner) { call(update_camera, ctx, base, {partner.camera}); }, true);
    rounds = true, act.game(ctx, base), rounds = false;
    for_partners(memory, [&](Partner& partner) {
        call(update_record, ctx, base, {memory.get(fight + kRecords + partner.side * 4)});
        call(check_values, ctx, base, {partner.side, partner.member});
    }, true);
}
Hook act{0x82197670, Act};

// After all have moved: (fight).
extern Hook move;
void Move(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    rounds = true, move.game(ctx, base), rounds = false;
    for_partners(memory, [&](Partner& partner) {
        call(end_values, ctx, base, {partner.side, partner.member});
        if (partner.crowd()) return;
        const uint32_t sound = memory.get(partner.sound + 4), voice = call(fighter_voice, ctx, base, {partner.side});
        PPCContext own = ctx;
        own.r3.u64 = partner.side, fighter_speed.game(own, base);
        own.r3.u64 = sound, own.r4.u64 = voice, own.r5.u64 = memory.get(partner.fighter + 0x280 + (memory.get(partner.fighter + 0x9BC) + 0x62) * 4);
        update_sound.game(own, base);
        call(update_voice, ctx, base, {sound}), call(finish_sound, ctx, base, {sound});
    }, true);
}
Hook move{0x82197958, Move};

// The cameras of the sides: (fight).
extern Hook move_cameras;
void MoveCameras(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    move_cameras.game(ctx, base);
    for_partners(memory, [&](Partner& partner) { call(follow_camera, ctx, base, {partner.camera}), call(finish_camera, ctx, base, {partner.camera}); }, true);
}
Hook move_cameras{0x82197DC0, MoveCameras};

// Auras, trails and beams. The game knows them by the side only, so each one keeps who stood there when it was made, and is moved and drawn with those in place.
constexpr uint32_t kEffectSize = 0x710, kEffectSide = 0x2D8, kEffectNext = 0x700;
std::array<std::array<uint32_t, 2>, 128> made_by;
uint32_t effect_number(const Memory& memory, uint32_t effect) { return (effect - memory.get(memory.get(kEffectList))) / kEffectSize; }

template <Hook* hook>
void NewEffect(PPCContext& __restrict ctx, uint8_t* base) {
    hook->game(ctx, base);
    RememberEffect(ctx.r3.u32);
}
extern Hook new_effect, new_effect_too;
Hook new_effect{0x82246BF0, NewEffect<&new_effect>}, new_effect_too{0x82242548, NewEffect<&new_effect_too>};

extern Hook move_effect, draw_effect;
template <Hook* hook>
void EachEffect(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t number = partners.empty() ? ~0u : effect_number(memory, ctx.r3.u32);
    if (number >= made_by.size()) return hook->game(ctx, base);
    const auto maker = [&](int side) { const int id = id_of(made_by[number][size_t(side)]); return there(id) ? id : side; };
    const int one = maker(0), other = maker(1);
    // One that is not to be seen needs nobody in place: the game looks at that first.
    const uint32_t state = memory.get(ctx.r3.u32 + 708);
    if (hook == &draw_effect && ((state & 0x804) || !(state & 0x400) || !(memory.get(ctx.r3.u32 + 820) & 4))) return hook->game(ctx, base);
    const Pair pair(memory, one, other);
    hook->game(ctx, base);
}
Hook move_effect{0x8224BA00, EachEffect<&move_effect>}, draw_effect{0x8224C950, EachEffect<&draw_effect>};

// An effect gets a signal, and hands it on to those that came out of it: (list, number, which one). With a crowd the store of effects is often full. The game
// then has no number for a new one, but signals to it all the same, and goes round in what lies before the store.
extern Hook signal_effect;
void SignalEffect(PPCContext& __restrict ctx, uint8_t* base) {
    static std::array<bool, made_by.size()> on_the_way;
    const uint32_t number = ctx.r4.u32;
    if (partners.empty()) return signal_effect.game(ctx, base);
    if (number >= on_the_way.size() || std::exchange(on_the_way[number], true)) return;
    signal_effect.game(ctx, base);
    on_the_way[number] = false;
}
Hook signal_effect{0x82242460, SignalEffect};

// Something new flies out of an effect: (effect, its place in the store). The game does not look whether the store is empty.
extern Hook new_particle;
void NewParticle(PPCContext& __restrict ctx, uint8_t* base) {
    if (partners.empty() || ctx.r4.u32) new_particle.game(ctx, base);
}
Hook new_particle{0x823AA320, NewParticle};

// A fighter lets go of the ball it charges: (what it charges, ...). The game does not look whether the ball is still in its list. With a full store of effects it
// may be gone, and then there is none: the game has a way for that.
extern Hook release_ball;
void ReleaseBall(PPCContext& __restrict ctx, uint8_t* base) {
    constexpr uint32_t kNext = 4, kNumber = 12, kGone = 28, kBalls = 32, kBall = 68;
    const Memory memory{base};
    const uint32_t charged = ctx.r3.u32, number = memory.get(charged + kBall);
    uint32_t ball = int(number) < 0 ? 0 : memory.get(charged + kBalls);
    while (ball && ((base_byte(memory, ball + kGone) & 1) || memory.get(ball + kNumber) != number)) ball = memory.get(ball + kNext);
    if (!ball) memory.set(charged + kBall, ~0u);
    release_ball.game(ctx, base);
}
Hook release_ball{0x821A91B0, ReleaseBall};

// All effects of a side go, as its fighter changes its form: (list, side). Those of the others on that side stay.
extern Hook end_effects;
void EndEffects(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t list = ctx.r3.u32, side = ctx.r4.u32;
    if (partners.empty() || side > 1) return end_effects.game(ctx, base);
    const uint32_t now = fighter_of(in_place[side] < 0 ? int(side) : in_place[side] + 2), hidden = side + 0x100;
    for (uint32_t effect = memory.get(list + 4); effect; effect = memory.get(effect + kEffectNext))
        if (const uint32_t by = made_by[effect_number(memory, effect) % made_by.size()][side]; memory.get(effect + kEffectSide) == side && by != now && id_of(by) >= 0) memory.set(effect + kEffectSide, hidden);
    end_effects.game(ctx, base);
    for (uint32_t effect = memory.get(list + 4); effect; effect = memory.get(effect + kEffectNext))
        if (memory.get(effect + kEffectSide) == hidden) memory.set(effect + kEffectSide, side);
}
Hook end_effects{0x82246AE8, EndEffects};

// A partner leaves the fight. Its model is put aside as one before a change of form is, for the picture before this one may still be drawn: room() lets it go.
// Without a model it is as before the fight, so a fight again brings it back.
Hook empty_effects{0x82244AB8, nullptr}, take_model{0x82196948, nullptr}, release_character{0x8226CF30, nullptr}, unlink{0x82173ED8, nullptr};
void leave(const PPCContext& ctx, const Memory& memory, int id) {
    uint8_t* const base = memory.base;
    Partner& partner = partners[size_t(id) - 2];
    const uint32_t side = partner.side, fight = fight_of(memory), models = memory.get(memory.get(kBattle) + 0x34);
    {
        const Pair pair(memory, id, -1);
        PPCContext own_ctx = ctx;
        own_ctx.r3.u64 = memory.get(kEffectList), own_ctx.r4.u64 = side;
        EndEffects(own_ctx, base);
        const uint32_t now = side_setup(memory, side) + 0xE18, last = now + 4;
        if (int(memory.get(last)) >= 0) call(release_character, ctx, base, {models, memory.get(last)});
        call(unlink, ctx, base, {models + 12, memory.get(models + 0x3C + memory.get(now) * 4) + 4});
        call(empty_effects, ctx, base, {side}), call(take_model, ctx, base, {fight, side});
        for (const uint32_t at : {now, now + 8}) memory.set(at + 4, memory.get(at)), memory.set(at, ~0u);
        memory.set(places(memory, side)[kModelPlace].at, 0);
    }
    for (const uint32_t list : {kActors, kActorsToo}) memory.set(fight + list + partner.slot * 4, partner.helper);
    partner.state = Partner::kNone, partner.left = ticks;
}

// Draws one model: (its body, which picture). What is to be drawn is noted in a place of 3 MB, and the game does not look whether it is full. The effects and
// displays come later and need up to 1 MB.
// shortcut: bodies of the crowd that do not fit are left out in the order of the list, sort them by distance if somebody sees that
extern Hook draw_body;
std::vector<uint32_t> crowd_bodies;
void DrawBody(PPCContext& __restrict ctx, uint8_t* base) {
    constexpr uint32_t kLists = 0x8264C9D0, kForTheRest = 1'300'000;
    const Memory memory{base};
    if (!crowd_bodies.empty() && std::ranges::find(crowd_bodies, ctx.r3.u32) != crowd_bodies.end()) {
        const uint32_t notes = memory.get(memory.get(kLists) + 20), start = memory.get(notes + 4 + memory.get(notes + 24) * 4);
        if (memory.get(notes + 16) - start > memory.get(notes + 28) - kForTheRest) return;
    }
    draw_body.game(ctx, base);
}
Hook draw_body{0x8212C7C0, DrawBody};

// Draws the models: (models, which picture). Four of them can have fine shadows on themselves, the game has no room to note more.
extern Hook draw_models;
void DrawModels(PPCContext& __restrict ctx, uint8_t* base) {
    constexpr uint32_t kFineShadows = 0x24;
    const Memory memory{base};
    if (partners.empty()) return draw_models.game(ctx, base);
    const uint32_t models = ctx.r3.u32;
    std::vector<std::pair<uint32_t, uint32_t>> without;
    int with = 0;
    if (partners.size() > 2) {
        const auto is_own = [&](uint32_t model) { return model == memory.get(models + 0x3C + memory.get(side_setup(memory, 0) + 0xE18) * 4) || model == memory.get(models + 0x3C + memory.get(side_setup(memory, 1) + 0xE18) * 4); };
        for (uint32_t link = memory.get(models + 0xC); link; link = memory.get(link + 4))
            if (const uint32_t model = link - 4, fine = memory.get(model + kFineShadows); fine && !is_own(model) && ++with > 2) without.emplace_back(model, fine);
    }
    for (const auto& [model, fine] : without) memory.set(model + kFineShadows, 0);
    // Whether a model is seen comes from the actor with its number, and that is the one of the side.
    constexpr uint32_t kActor = 0x20, kSeen = 2, kHidden = 3;
    std::vector<std::pair<uint32_t, uint32_t>> actors;
    for (int id = 2; id < count(); ++id) {
        const Partner& partner = partners[size_t(id) - 2];
        if (!there(id)) continue;
        const Pair pair(memory, id, -1);
        const uint32_t model = memory.get(models + 0x3C + memory.get(side_setup(memory, partner.side) + 0xE18) * 4);
        actors.emplace_back(model, memory.get(model + kActor));
        if (partner.crowd()) crowd_bodies.push_back(memory.get(model + 0x10));
        memory.set(model + kActor, !partner.crowd() ? partner.slot : base_byte(memory, partner.fighter + kShown) & 2 ? kSeen : kHidden);
    }
    const uint32_t list = fight_of(memory) + kActorsToo, second = memory.get(list + kSeen * 4), third = memory.get(list + kHidden * 4);
    if (!held.empty()) memory.set(list + kSeen * 4, shown), memory.set(list + kHidden * 4, unshown);
    draw_models.game(ctx, base);
    crowd_bodies.clear();
    if (!held.empty()) memory.set(list + kSeen * 4, second), memory.set(list + kHidden * 4, third);
    for (const auto& [model, actor] : actors) memory.set(model + kActor, actor);
    for (const auto& [model, fine] : without) memory.set(model + kFineShadows, fine);
}
Hook draw_models{0x8226C208, DrawModels};

Hook* const all[] = {&new_particle, &release_ball, &signal_effect, &count_helpers, &end_attack, &play_attack, &reset_computer, &update_camera, &follow_camera, &finish_camera, &update_record,
    &reset_values, &check_values, &end_values, &fighter_speed, &fighter_voice, &update_sound, &update_voice, &finish_sound, &find_display,
    &reset_actor, &to_start, &models_to_start, &values_to_start, &move, &find_hits, &find_clash, &others_left, &form_menu, &think, &read_inputs,
    &act, &move_cameras, &draw_body, &draw_models, &new_effect, &new_effect_too, &move_effect, &draw_effect, &end_effects, &link, &begin,
    &empty_effects, &take_model, &release_character, &unlink};

}  // namespace

void RememberEffect(uint32_t number) {
    if (partners.empty() || number >= made_by.size()) return;
    for (int side = 0; side < 2; ++side) made_by[number][size_t(side)] = fighter_of(in_place[side] < 0 ? side : in_place[side] + 2);
}
std::span<Hook* const> tag_team::FightHooks() { return all; }
