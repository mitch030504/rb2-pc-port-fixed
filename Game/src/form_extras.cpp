#include "form_extras.h"

#include <algorithm>
#include <utility>

#include "custom_sets.h"
#include "hook.h"
#include "mods.h"

namespace {

using rb2::modloader::AddedCharacters;
using rb2::modloader::FormExtras;

const FormExtras* extras(uint32_t character) {
    const auto* const added = GetAddedCharacters();
    return added ? added->extras(character) : nullptr;
}

struct Fighter {
    static constexpr uint32_t kEntry = 20, kSide = 24, kCharacter = 36, kLoops = 520, kDestination = 528, kPhase = 2492, kEffect = 2740, kWithPartner = 6636;
};

uint32_t transforming = 0;        // the fighter whose transformation runs right now, or 0
uint32_t started_as[2];           // by side: the character it was at the beginning
bool loop_done[2];

// A step of the transformation: (fighter, message). Message 1 begins it.
extern Hook transform;
void Transform(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t fighter = ctx.r3.u32, message = ctx.r4.u32, side = GetAddedCharacters() ? memory.get(fighter + Fighter::kSide) : 2;
    if (side > 1) return transform.game(ctx, base);
    const auto* const own = extras(memory.get(fighter + Fighter::kCharacter));
    if (message < 2) started_as[side] = memory.get(fighter + Fighter::kCharacter);
    // The waiting part ends after a fixed time (4), or with its animation (3).
    const uint32_t phase = memory.get(fighter + Fighter::kPhase);
    if (message < 2 || phase > 1) loop_done[side] = false;
    else if (message == 17 && phase == 1) loop_done[side] = true;
    uint32_t changed[2]{};
    if (own && own->whole_loop && message > 1 && phase < 2 && !loop_done[side]) {
        const uint32_t fight = memory.get(memory.get(0x8264C31C) + 60);
        const uint32_t partner = fight && memory.get(fighter + Fighter::kWithPartner) ? memory.get(fight + 18532 + side * 4) : 0;
        size_t i = 0;
        for (const uint32_t one : {fighter, partner})
            if (one && memory.get(one + Fighter::kLoops) == 4) memory.set(one + Fighter::kLoops, 3), changed[i++] = one;
    }
    const uint32_t before = std::exchange(transforming, fighter);
    transform.game(ctx, base);
    transforming = before;
    // Back in its first form nothing of the others stays.
    const auto& forms = GetAddedCharacters()->forms();
    const uint32_t to = memory.get(fighter + Fighter::kDestination) - AddedCharacters::kFirst, from = started_as[side] - AddedCharacters::kFirst;
    if (message == 1 && to < forms.size() && from < forms.size() && from != to && forms[to].form->index == 0) memory.set(fighter + Fighter::kEffect, 0);
    for (const uint32_t one : changed)
        if (one && memory.get(one + Fighter::kLoops) == 3) memory.set(one + Fighter::kLoops, 4);
}
Hook transform{0x821F51E8, Transform};

// Plays a sound at a place: (manager, bank, sound, ...) gives its number, or -1. Bank 1 has the sounds that all characters share.
extern Hook play_shared;
void PlayShared(PPCContext& __restrict ctx, uint8_t* base) {
    constexpr uint32_t kSounds = 0x820BB298, kEffects = 11;  // three for each effect of a transformation
    const Memory memory{base};
    if (transforming && ctx.r4.u32 == 1 && ctx.r5.u32) {
        const auto* own = extras(memory.get(transforming + Fighter::kDestination));
        if (!own || own->transformation_sounds.empty()) own = extras(memory.get(transforming + Fighter::kCharacter));
        const uint32_t effect = memory.get(transforming + Fighter::kEffect);
        const int32_t wanted = own && effect < std::min<size_t>(kEffects, own->transformation_sounds.size()) ? own->transformation_sounds[effect] : -1;
        for (uint32_t i = 0; wanted >= 0 && i < 3; ++i) {
            if (memory.get(kSounds + (effect * 3 + i) * 4) != ctx.r5.u32) continue;
            if (wanted >= int32_t(kEffects)) return void(ctx.r3.s64 = -1);
            ctx.r5.u64 = memory.get(kSounds + (uint32_t(wanted) * 3 + i) * 4);
            break;
        }
    }
    play_shared.game(ctx, base);
}
Hook play_shared{0x82189A88, PlayShared};

FormExtras::Quiet now_quiet(const Memory& memory) {
    const uint32_t side = transforming ? memory.get(transforming + Fighter::kSide) : 2;
    if (const auto* const own = side < 2 ? extras(started_as[side]) : nullptr)
        for (const auto& branch : own->quiet)
            if (branch.destination == memory.get(transforming + Fighter::kDestination)) return branch;
    return {};
}

// A character says a line: (voice, character, line).
extern Hook say_line;
void SayLine(PPCContext& __restrict ctx, uint8_t* base) {
    const auto off = now_quiet({base});
    const uint32_t line = ctx.r5.u32;
    if ((line == 99 && off.arrival_voice) || ((line == 193 || line == 194) && off.start_voice)) return;
    say_line.game(ctx, base);
}
Hook say_line{0x8218BA18, SayLine};

// Gives a fighter an expression: (fighter's model, expression, time).
extern Hook set_face;
void SetFace(PPCContext& __restrict ctx, uint8_t* base) {
    const auto off = now_quiet({base});
    if ((ctx.r4.u32 == 59 && off.arrival_face) || (ctx.r4.u32 == 60 && off.start_face)) return;
    set_face.game(ctx, base);
}
Hook set_face{0x8218FE58, SetFace};

// Where the game keeps who speaks before and after a fight.
struct Talk {
    static constexpr uint32_t kBattle = 52, kMembers = 56, kDraw = 76, kFirst = 84, kSecond = 96;  // each: side, line, face
};
uint32_t speaker(const Memory& memory, uint32_t talk, uint32_t side) {
    const uint32_t member = memory.get(memory.get(talk + Talk::kBattle) + side * 3048 + 3608) + 15;
    return memory.get(memory.get(memory.get(talk + Talk::kMembers) + member * 4) + 24);
}
// The line for this opponent. When both have several, the second speaker takes the second one.
const FormExtras::Line* line_for(const std::vector<FormExtras::Line>& lines, uint32_t opponent, size_t wanted = 0) {
    const FormExtras::Line* found = nullptr;
    for (const auto& line : lines)
        if (line.opponent == opponent && (!found || wanted)) {
            if (found) --wanted;
            found = &line;
        }
    return found;
}

extern Hook talk_before;
void TalkBefore(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t talk = ctx.r3.u32;
    talk_before.game(ctx, base);
    if (!GetAddedCharacters()) return;
    const uint32_t characters[] = {speaker(memory, talk, 0), speaker(memory, talk, 1)};
    const FormExtras::Line* own[2]{};
    for (uint32_t side = 0; side < 2; ++side)
        if (const auto* const extra = extras(characters[side])) own[side] = line_for(extra->intro, characters[1 - side], side);
    if (!own[0] && !own[1]) return;
    uint32_t lines[2], faces[2];
    for (const uint32_t at : {talk + Talk::kFirst, talk + Talk::kSecond}) {
        const uint32_t side = memory.get(at) & 1;
        lines[side] = own[side] ? own[side]->line : memory.get(at + 4), faces[side] = memory.get(at + 8);
    }
    const uint32_t first = own[0] ? own[0]->order == 2 : own[1]->order != 2;
    for (const auto& [at, side] : {std::pair{talk + Talk::kFirst, first}, {talk + Talk::kSecond, 1 - first}}) memory.set(at, side), memory.set(at + 4, lines[side]), memory.set(at + 8, faces[side]);
}
Hook talk_before{0x82230380, TalkBefore};

extern Hook talk_after;
void TalkAfter(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t talk = ctx.r3.u32;
    talk_after.game(ctx, base);
    if (!GetAddedCharacters() || memory.get(talk + Talk::kDraw)) return;
    const uint32_t winner = memory.get(talk + Talk::kFirst) & 1;
    const auto* const own = extras(speaker(memory, talk, winner));
    if (const auto* const line = own ? line_for(own->victory, speaker(memory, talk, 1 - winner)) : nullptr) memory.set(talk + Talk::kFirst + 4, line->line);
}
Hook talk_after{0x82230B40, TalkAfter};

// Which action may break off which: the number of a character's row in the table is in its moveset.
Hook moveset_values{0x82191998, nullptr};
void with_own_cancels(const Hook& hook, PPCContext& __restrict ctx, uint8_t* base, uint32_t fighter) {
    const auto* const own = fighter && GetAddedCharacters() ? extras(Memory{base}.get(fighter + Fighter::kCharacter)) : nullptr;
    const uint32_t values = own && own->cancel_row ? call(moveset_values, ctx, base, {Memory{base}.get(fighter + Fighter::kEntry)}) : 0;
    if (!values) return hook.game(ctx, base);
    const uint8_t row = std::exchange(base[values + 140], uint8_t(own->cancel_row));
    hook.game(ctx, base);
    base[values + 140] = row;
}
extern Hook take_command, find_cancels;
void TakeCommand(PPCContext& __restrict ctx, uint8_t* base) { with_own_cancels(take_command, ctx, base, ctx.r3.u32); }
Hook take_command{0x821C1BB0, TakeCommand};
void FindCancels(PPCContext& __restrict ctx, uint8_t* base) {  // for the computer: (side)
    const Memory memory{base};
    const uint32_t fight = memory.get(memory.get(0x8264C31C) + 60);
    with_own_cancels(find_cancels, ctx, base, fight && ctx.r3.u32 < 2 ? memory.get(fight + 18524 + ctx.r3.u32 * 4) : 0);
}
Hook find_cancels{0x8225A390, FindCancels};

// The attacks and items a fighter begins with: (result, setup of the fight, character, -1 or the player's set 0 to 2).
// The player's sets are in the save file, which has none for added characters; they take the mod's.
Hook add_items{0x82257D70, nullptr}, use_items{0x82257F58, nullptr};  // (values, bits), (result, values, character)
extern Hook fighter_values;
void FighterValues(PPCContext& __restrict ctx, uint8_t* base) {
    constexpr uint32_t kSkills = 0x1C, kItems = 0x30, kNoItems = 4;
    const Memory memory{base};
    const uint32_t result = ctx.r3.u32, character = ctx.r5.u32, chosen = ctx.r6.u32 + 1;
    const auto* const own = GetAddedCharacters() ? extras(character) : nullptr;
    const bool added = character >= rb2::modloader::AddedCharacters::kFirst;
    if (added) ctx.r6.u64 = ~0ull;
    PPCContext before = ctx;
    fighter_values.game(ctx, base);
    rb2::modloader::FormExtras::Preset preset;
    if (const CustomSet* const set = added && chosen ? GetCustomSet(character, chosen - 1) : nullptr) {
        preset.skills = set->skills;
        for (const uint32_t item : set->items)
            if (item < preset.items.size() * 32) preset.items[item / 32] |= 1u << item % 32;
    } else if (own && !own->presets.empty() && (!chosen || added)) {
        preset = own->presets.at(chosen < own->presets.size() ? chosen : 0);
    } else {
        return;
    }
    for (uint32_t i = 0; i < 5; ++i) memory.set(result + kSkills + i * 4, preset.skills[i]);
    const uint32_t setup = memory.get(0x8264C384), fight = setup ? memory.get(setup) : 0;
    if ((fight && memory.get(fight + 8) & kNoItems) || std::ranges::all_of(preset.items, [](uint32_t bits) { return !bits; })) return;
    before.r1.u64 -= 256;  // room on the game's stack
    const uint32_t bits = before.r1.u32 + 128;
    for (uint32_t i = 0; i < preset.items.size(); ++i) memory.set(bits + i * 4, preset.items[i]);
    call(add_items, before, base, {result + kItems, bits});
    call(use_items, before, base, {result, result + kItems, character});
}
Hook fighter_values{0x82257630, FighterValues};

Hook* const all[] = {&add_items, &use_items, &fighter_values, &transform, &play_shared, &say_line, &set_face, &talk_before, &talk_after, &moveset_values, &take_command, &find_cancels};

}  // namespace

std::span<Hook* const> FormExtrasHooks() { return all; }
