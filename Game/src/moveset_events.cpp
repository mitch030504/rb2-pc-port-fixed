#include "moveset_events.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <map>
#include <mutex>
#include <numbers>

#include "clip_camera.h"
#include "hook.h"
#include "model_extras.h"
#include "mods.h"
#include "planet_destruction.h"
#include "second_looks.h"
#include "tag_team.h"
#include "world_draw.h"

namespace {

// What stands in a moveset at a time of a movement: the time, the kind (16 bits), a value (16 bits) and where the rest is.
enum Kind : uint32_t { kFirstTrigger = 5, kLastTrigger = 14, kOwnEffect = 20, kSignal = 21, kHold = 24, kCamera = 25, kTeleport = 29, kIntroSound = 33, kShowProps = 47, kSecondLook = 49, kFaceTrack = 50, kIntroLine = 52 };
constexpr uint32_t kOfHit = 0xFD, kOfMovement = 0xFE;  // values of kHold and kCamera
constexpr uint32_t kSkillEffects = 0xFF, kWithBone = 0x100;  // values of kSignal: the effects of the attack itself, and at another bone

// One side's part of the screen; the events of this tick are in here.
struct View {
    static constexpr uint32_t kSeen = 4, kValues = 16;
};
struct Fighter {
    static constexpr uint32_t kSide = 0x18, kPhase = 0x9BC, kClips = 0x408, kAction = 0xB90, kPursuit = 0xD40, kPursuitState = 0xD5C;
};
struct Effect {
    static constexpr uint32_t kSize = 0x710, kFlags = 0x2C4, kBank = 0x2C8, kOf = 0x2D0, kNumber = 0x2D4, kSide = 0x2D8, kSource = 0x2DC, kBone = 0x2E4;
};

Hook model_of{0x82191310, nullptr};        // (side)
Hook sounds_of{0x82191488, nullptr};       // (side)
Hook place_of_bone{0x823C5A58, nullptr};   // (model, bone, result, 0)
Hook turn_of_bone{0x8218F9D0, nullptr};    // (result, side, bone)
Hook start_effect{0x82242548, nullptr};    // (bank, description, 0)
Hook signal_effect{0x82242460, nullptr};   // (effects, number, bit); bit 2 ends it
Hook change_speed{0x8219A770, nullptr};    // (movement of a fighter, 0, 1, 0, 1), by the speed, for how long, 0
Hook pursue{0x821C7300, nullptr};          // (pursuit, start, distance, 0, 0, 0): puts a fighter beside the opponent within some frames

constexpr struct { uint32_t bank, number; } kEffects[8] = {{17, 0}, {17, 1}, {17, 2}, {18, 0}, {18, 1}, {19, 0}, {19, 1}, {19, 2}};

struct Side {
    uint32_t triggers = 0;  // of this tick, for the effects of the attack
    int32_t trigger_bone = -1;
    bool moving = false;
    float distance = 0;
    uint32_t ticks = 0, vanishing = 0;
    uint32_t clip = 0, phase = 0;
    struct {  // stays longer in the reaction to a hit
        uint32_t ticks = 0, left = 0, frozen = 0, attack = 0, attacker = 0;
        bool seen = false;
        float percent = -1, speed = 1, length = 24;  // of the reaction; its length in ticks
    } held;
    struct {
        int32_t effect = -1;
        uint32_t action = 0;  // ends when the fighter does something else; 0: goes on
    } own[8];
};
Side sides[kMostFighters];  // in Tag Team the fighters of a side take turns in its place
Side& side_now(uint32_t side) { return sides[InPlace(side)]; }

bool in_attack(uint32_t action) { return action - 0xA5 < 7; }

// The place of a running effect of a moveset, or 0.
uint32_t running(const Memory& memory, uint32_t side, uint32_t slot) {
    const int32_t number = side_now(side).own[slot].effect;
    const uint32_t effects = memory.get(0x8264C37C), list = effects ? memory.get(effects) : 0;
    if (number < 0 || number >= 128 || !list) return 0;
    const uint32_t at = list + uint32_t(number) * Effect::kSize;
    const bool same = (memory.get(at + Effect::kFlags) & 1) && memory.get(at + Effect::kBank) == kEffects[slot].bank &&
                      memory.get(at + Effect::kNumber) == kEffects[slot].number && memory.get(at + Effect::kSide) == side;
    return same ? at : 0;
}

void signal(const PPCContext& ctx, uint8_t* base, uint32_t side, uint32_t slot, uint32_t bit) {
    if (running({base}, side, slot)) call(signal_effect, ctx, base, {Memory{base}.get(0x8264C37C), uint32_t(side_now(side).own[slot].effect), bit});
}

void begin_effect(const PPCContext& ctx, uint8_t* base, uint32_t side, uint32_t bone, uint32_t data, uint32_t action) {
    const Memory memory{base};
    const uint32_t slot = data ? memory.get(data) : 0, flags = data ? memory.get(data + 4) : 0;
    const uint32_t model = call(model_of, ctx, base, {side});
    if (slot >= 8 || !model) return;
    PPCContext own = ctx;
    own.r1.u64 -= 768;  // room on the game's stack
    const uint32_t room = own.r1.u32 + 256, place = room + 0x20, turn = room + 0x30;
    std::fill_n(base + room, 0x100, uint8_t(0));
    call(place_of_bone, own, base, {model, bone, place, 0});
    if (const float up = data ? get_float(memory, data + 12) : 0; std::abs(up) < 1000) set_float(memory, place + 4, get_float(memory, place + 4) + up);
    call(turn_of_bone, own, base, {turn, side, bone});
    memory.set(room, flags & 1);  // goes on until it gets a signal
    memory.set(room + 4, kEffects[slot].number);
    memory.set(room + 8, side);
    memory.set(room + 12, side);
    memory.set(room + 16, ~0u);
    memory.set(room + 20, bone);
    const float size = data ? get_float(memory, data + 8) : 1;
    set_float(memory, room + 0x44, size > 0 && size < 1000 ? size : 1);
    memory.set(room + 0x50, memory.get(0x820C56E4));  // as the game does it for its own
    const uint32_t made = call(start_effect, own, base, {kEffects[slot].bank, room, 0});
    RememberEffect(made);
    side_now(side).own[slot] = {int32_t(made), flags & 2 ? action : 0};
}

void move(const PPCContext& ctx, uint8_t* base, uint32_t fighter, float distance, bool start) {
    PPCContext own = ctx;
    own.f1.f64 = distance;
    call(pursue, own, base, {fighter + Fighter::kPursuit, start, 0, 0, 0});
}

void teleport(const PPCContext& ctx, uint8_t* base, uint32_t side, uint32_t fighter, uint32_t value, uint32_t data) {
    const Memory memory{base};
    const uint32_t state = memory.get(fighter + Fighter::kPursuitState);
    if (!in_attack(memory.get(fighter + Fighter::kAction)) || !state) return;
    Side& of = side_now(side);
    const float given = data ? get_float(memory, data) : 0;
    if ((value & ~1u) == 2) {  // the game's effect of vanishing, for some ticks
        of.vanishing = value == 3 && given > 0 && given < 60 ? std::max(1u, uint32_t(given * 60 + .5f)) : 20;
        return;
    }
    of.distance = given > .01f && given < 100 ? given : 3;
    if (value == 1) of.distance = -of.distance;  // in front of the opponent
    of.moving = true, of.ticks = 0;
    memory.set(state + 80, 0);
    move(ctx, base, fighter, of.distance, true);
}

// (ticks, ticks without any movement): the opponent takes at least so long to come to itself again.
void hold(const Memory& memory, uint32_t opponent, uint32_t attack, uint32_t data) {
    const uint32_t ticks = std::min(memory.get(data), 120u), frozen = memory.get(data + 4);
    if (!ticks) return;
    auto& held = side_now(opponent).held;
    if (!held.left) held = {};
    held.left = ticks == 1 ? 1 : std::max(ticks, held.left);  // 1 ends it
    held.frozen = ticks == 1 || frozen > 10 ? 0 : frozen;
    held.attack = attack, held.attacker = fighter(memory, opponent ^ 1), held.ticks = 0, held.seen = false;
}

void hold_on(const PPCContext& ctx, uint8_t* base, uint32_t side, uint32_t at) {
    constexpr uint32_t kMovement = 0x280, kSpeed = 0xA04, kHitStop = 0xA14;
    const Memory memory{base};
    auto& held = side_now(side).held;
    if (!held.left || !--held.left) return;
    const uint32_t ticks = held.ticks++, action = memory.get(at + Fighter::kAction);
    if (!held.attacker || memory.get(held.attacker + Fighter::kAction) != held.attack) return void(held = {});
    if (action != 0x59 && action != 0x5A) {
        if (held.seen || ticks >= 4) held = {};
        return;
    }
    held.seen = true;
    PPCContext own = ctx;
    own.r3.u64 = at + kMovement;
    clip_percent.game(own, base);
    const float percent = float(own.f1.f64);
    if (held.percent >= 0 && percent > held.percent + .01f && held.speed > .01f)
        if (const float length = held.speed * 100 / (percent - held.percent); length > 4 && length < 200) held.length = length;
    held.percent = percent;
    if (ticks < held.frozen) {
        held.speed = 0;
    } else {
        if ((memory.get(at + kHitStop) >> 24 & 1) && get_float(memory, at + kSpeed) == 0) return void(held.speed = 0);  // the game holds it itself
        held.speed = percent < 45 ? 1 : std::clamp(std::max(100 - percent, 0.f) / 100 * held.length / float(held.left), .25f, 1.f);
        if (held.speed > .999f) return;
    }
    PPCContext with = ctx;
    with.f1.f64 = held.speed, with.f2.f64 = 0, with.f3.f64 = 0;
    call(change_speed, with, base, {at + kMovement, 0, 1, 0, 1});
}

// A sound that the game plays with those of the movement: 0 of the common bank, 1 of the character's own.
void add_sound(const PPCContext& ctx, uint8_t* base, uint32_t side, uint32_t bank, uint32_t sound) {
    const Memory memory{base};
    const uint32_t sounds = call(sounds_of, ctx, base, {side}), of_fighter = sounds ? memory.get(sounds + 4) : 0, list = of_fighter ? memory.get(of_fighter + 12) : 0;
    const uint32_t count = list ? memory.get(list + 0x224) : 16;
    if (count >= 16) return;
    const uint32_t row = list + 0x228 + count * 16;
    memory.set(row, bank), memory.set(row + 4, sound), memory.set(row + 8, 0), memory.set(row + 12, 0);
    memory.set(list + 0x224, count + 1);
}

// An effect that an attack brought itself takes the signals of the events 5 to 14; ours are added to them.
extern Hook triggers;
void Triggers(PPCContext& __restrict ctx, uint8_t* base) {
    const uint32_t side = ctx.r3.u32, bits = ctx.r4.u32;
    triggers.game(ctx, base);
    if (side < 2 && side_now(side).triggers) Memory{base}.set(bits, Memory{base}.get(bits) | side_now(side).triggers);
}
Hook triggers{0x8223F450, Triggers};

extern Hook effect_tick;
void EffectTick(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t at = ctx.r3.u32, side = memory.get(at + Effect::kSource);
    if (side < 2 && side_now(side).trigger_bone >= 0 && (memory.get(at + Effect::kOf) & 3) == 1) {
        memory.set(at + Effect::kBone, uint32_t(side_now(side).trigger_bone));
        memory.set(at + Effect::kFlags, memory.get(at + Effect::kFlags) | 0x10000);
    }
    effect_tick.game(ctx, base);
}
Hook effect_tick{0x8224BA00, EffectTick};

// Whether the effects of a bank go on and are drawn: (side, bank) and (side, bank, fighter). The game stops these two banks for its own use of them.
bool of_moveset(const Memory& memory, uint32_t side, uint32_t bank) {
    if (side > 1 || (bank != 18 && bank != 19)) return false;
    for (uint32_t slot = 0; slot < 8; ++slot)
        if (kEffects[slot].bank == bank && running(memory, side, slot)) return true;
    return false;
}
extern Hook goes_on, is_drawn;
void GoesOn(PPCContext& __restrict ctx, uint8_t* base) {
    const uint32_t side = ctx.r3.u32, bank = ctx.r4.u32;
    goes_on.game(ctx, base);
    if (!ctx.r3.u32 && of_moveset({base}, side, bank)) ctx.r3.u64 = 1;
}
Hook goes_on{0x8223F060, GoesOn};
void IsDrawn(PPCContext& __restrict ctx, uint8_t* base) {
    const uint32_t side = ctx.r3.u32, bank = ctx.r4.u32;
    is_drawn.game(ctx, base);
    if (!ctx.r3.u32 && of_moveset({base}, side, bank)) ctx.r3.u64 = 1;
    if (IsHiddenByCamera({base}, side)) ctx.r3.u64 = 0;
}
Hook is_drawn{0x8223F180, IsDrawn};

// Where a file puts an effect besides its place in the game. The game leaves these words alone; they are 0 in its own files.
struct EffectFile {
    static constexpr uint32_t kLarger = 0x64, kMoved = 0x68, kTurned = 0x74;
};
using Three = std::array<float, 3>;
Three get_three(const Memory& memory, uint32_t at) { return {get_float(memory, at), get_float(memory, at + 4), get_float(memory, at + 8)}; }
void set_three(const Memory& memory, uint32_t at, const Three& to) {
    for (uint32_t i = 0; i < 3; ++i) set_float(memory, at + i * 4, to[i]);
}
bool is_set(const Three& of) { return of != Three{} && std::ranges::all_of(of, [](float n) { return std::abs(n) < 1000; }); }

// Gives a part of an effect its place: (part, places).
extern Hook place_part;
void PlacePart(PPCContext& __restrict ctx, uint8_t* base) {
    constexpr uint32_t kFlags = 0x3E0, kStays = 0xA0, kPlace = 0x3B0, kFile = 0x6A4;
    const Memory memory{base};
    const uint32_t part = ctx.r3.u32;
    const bool stays = (memory.get(part + kFlags) & kStays) == kStays;
    place_part.game(ctx, base);
    const uint32_t file = stays ? 0 : memory.get(part + kFile);
    if (const Three by = file ? get_three(memory, file + EffectFile::kMoved) : Three{}; is_set(by)) {
        Three place = get_three(memory, part + kPlace);
        for (size_t i = 0; i < 3; ++i) place[i] += by[i];
        set_three(memory, part + kPlace, place);
    }
}
Hook place_part{0x823ACFC0, PlacePart};

// The same for an effect between two places, such as a beam: (effect).
extern Hook place_line;
void PlaceLine(PPCContext& __restrict ctx, uint8_t* base) {
    constexpr uint32_t kFiles = 0x14, kFrom = 0x220, kTo = 0x230;
    const Memory memory{base};
    const uint32_t effect = ctx.r3.u32, files = memory.get(effect + kFiles), file = files ? memory.get(files) : 0;
    const Three by = file ? get_three(memory, file + EffectFile::kMoved) : Three{};
    if (!is_set(by)) return place_line.game(ctx, base);
    const Three from = get_three(memory, effect + kFrom), to = get_three(memory, effect + kTo);
    Three moved_from = from, moved_to = to;
    for (size_t i = 0; i < 3; ++i) moved_from[i] += by[i], moved_to[i] += by[i];
    set_three(memory, effect + kFrom, moved_from), set_three(memory, effect + kTo, moved_to);
    place_line.game(ctx, base);
    set_three(memory, effect + kFrom, from), set_three(memory, effect + kTo, to);
}
Hook place_line{0x823AC188, PlaceLine};

// Moves a particle: (particle). It ends up at 0x470, going to 0x480, from the middle at 0x3B0.
extern Hook move_particle;
void MoveParticle(PPCContext& __restrict ctx, uint8_t* base) {
    constexpr uint32_t kMiddle = 0x3B0, kPlace = 0x470, kWay = 0x480, kFile = 0x6A4;
    const Memory memory{base};
    const uint32_t particle = ctx.r3.u32;
    move_particle.game(ctx, base);
    const uint32_t file = memory.get(particle + kFile);
    if (!file) return;
    const float larger = get_float(memory, file + EffectFile::kLarger);
    const Three angles = get_three(memory, file + EffectFile::kTurned);
    if (!(std::abs(larger) < 1000) || (larger == 0 && !is_set(angles))) return;
    const auto turned = [&](Three v) {
        for (size_t axis = 0; axis < 3 && is_set(angles); ++axis) {
            const float angle = angles[axis] * std::numbers::pi_v<float> / 180, c = std::cos(angle), s = std::sin(angle);
            float &a = v[(axis + 1) % 3], &b = v[(axis + 2) % 3];
            const float was = a;
            a = c * was - s * b, b = s * was + c * b;
        }
        return v;
    };
    const Three middle = get_three(memory, particle + kMiddle);
    Three place = get_three(memory, particle + kPlace);
    for (size_t i = 0; i < 3; ++i) place[i] = (place[i] - middle[i]) * (larger + 1);
    place = turned(place);
    for (size_t i = 0; i < 3; ++i) place[i] += middle[i];
    set_three(memory, particle + kPlace, place);
    set_three(memory, particle + kWay, turned(get_three(memory, particle + kWay)));
}
Hook move_particle{0x823AF8F8, MoveParticle};

// The props that are there, by the address of their model.
struct Prop {
    bool hidden = false;
    bool own = false, glows = false;  // of a mod
    float turn = 0;
    bool plain = false;  // without outline and back sides
};
std::map<uint32_t, Prop> props;
std::mutex props_lock;
bool props_hidden = false;
std::chrono::steady_clock::time_point props_since;

void show_props(bool shown) {
    const std::lock_guard lock(props_lock);
    props_hidden = !shown, props_since = std::chrono::steady_clock::now();
    for (auto& [model, prop] : props) prop.hidden = !shown;
}

// Sets up a model of a fight: (its place, what was loaded, side, whether it is new). Prop 108 is the model of character 508.
extern Hook set_up_model;
void SetUpModel(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t place = ctx.r3.u32, number = memory.get(ctx.r4.u32 + 0xD8);
    const bool made = ctx.r6.u32 != 0;
    set_up_model.game(ctx, base);
    const uint32_t model = made ? memory.get(place + 16) : 0;
    if (!model) return;
    const std::lock_guard lock(props_lock);
    if (number < 400) return void(props.erase(model));
    const auto file = GetProps().find(number - 400);
    const bool own = file != GetProps().end();
    std::error_code error;
    // The event may come before the prop.
    props[model] = {props_hidden && std::chrono::steady_clock::now() - props_since < std::chrono::seconds(5), own, own && !std::filesystem::exists(file->second[0].parent_path() / "no_glow", error), 0, number >= 520};
}
Hook set_up_model{0x8226BB60, SetUpModel};

// Whether a model is out of the picture: (model).
extern Hook is_out_of_view;
void IsOutOfView(PPCContext& __restrict ctx, uint8_t* base) {
    constexpr uint32_t kModel = 0x820C56E0, kGlow = 1332;
    const Memory memory{base};
    const uint32_t model = ctx.r3.u32;
    is_out_of_view.game(ctx, base);
    const std::lock_guard lock(props_lock);
    const auto known = props.find(model);
    if (known == props.end() || memory.get(model) != kModel) return;
    Prop& prop = known->second;
    if (prop.own || prop.hidden) ctx.r3.u64 = prop.hidden;
    if (!prop.own) return;
    // As in the original, a prop of a mod glows softly.
    prop.turn = std::fmod(prop.turn + 6, 360.f);
    set_float(memory, model + kGlow, prop.glows ? .6f - .1f * std::sin(prop.turn * 3.14159265f / 180) : 0);
}
Hook is_out_of_view{0x823C5CB8, IsOutOfView};

bool is_plain(uint32_t model) {
    const std::lock_guard lock(props_lock);
    const auto known = props.find(model);
    return known != props.end() && known->second.plain;
}

// The outline of a model: (model, view). Props from 120 up have none, as in the original.
extern Hook draw_outline;
void DrawOutline(PPCContext& __restrict ctx, uint8_t* base) {
    if (!is_plain(ctx.r3.u32)) draw_outline.game(ctx, base);
}
Hook draw_outline{0x8212EB98, DrawOutline};

// The states of a part of a model: (model, ...). A material with two sides turns the culling off, if the model allows it.
template <Hook* kHook>
void PartStates(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t flags = ctx.r3.u32 + 84, before = memory.get(flags);
    const bool plain = before & 1 && is_plain(ctx.r3.u32);
    if (plain) memory.set(flags, before & ~1u);
    kHook->game(ctx, base);
    if (plain) memory.set(flags, before);
}
extern Hook solid_states, blended_states;
Hook solid_states{0x823C83C0, PartStates<&solid_states>}, blended_states{0x823C8118, PartStates<&blended_states>};

Hook* const all[] = {&model_of, &sounds_of, &place_of_bone, &turn_of_bone, &start_effect, &signal_effect, &change_speed, &pursue, &triggers, &effect_tick, &goes_on, &is_drawn,
                     &place_part, &place_line, &move_particle, &set_up_model, &is_out_of_view, &draw_outline, &solid_states, &blended_states};

}  // namespace

void MovesetEvents(const PPCContext& ctx, uint8_t* base, uint32_t view) {
    const Memory memory{base};
    const uint32_t side = memory.get(view), at = side < 2 ? fighter(memory, side) : 0;
    if (side > 1) return;
    Side& of = side_now(side);
    if (!at) return void(std::ranges::fill(sides, Side{}));
    const uint32_t action = memory.get(at + Fighter::kAction);
    of.triggers = 0, of.trigger_bone = -1;
    hold_on(ctx, base, side, at);
    for (uint32_t slot = 0; slot < 8; ++slot)
        if (of.own[slot].action && of.own[slot].action != action) signal(ctx, base, side, slot, 2), of.own[slot] = {};

    if (of.moving) {
        const uint32_t state = memory.get(at + Fighter::kPursuitState);
        of.moving = in_attack(action) && state && of.ticks++ < 600 && memory.get(state + 80) < 6;
        if (of.moving) move(ctx, base, at, of.distance, false);
    }

    const uint32_t phase = memory.get(at + Fighter::kPhase), clip = memory.get(at + Fighter::kClips + std::min(phase, 15u) * 4);
    if (const auto* const added = GetAddedCharacters(); added && (clip != of.clip || phase != of.phase))
        if (const auto* const own = added->extras(memory.get(at + 36)))
            if (const auto sound = own->clip_sounds.find(clip); sound != own->clip_sounds.end()) add_sound(ctx, base, side, 0, sound->second);
    of.clip = clip, of.phase = phase;

    const auto seen = [&](uint32_t kind) { return base[view + View::kSeen + kind / 8] >> (kind % 8) & 1; };
    for (uint32_t kind = kFirstTrigger; kind <= kLastTrigger; ++kind)
        if (const uint32_t value = seen(kind) ? memory.get(view + View::kValues + kind * 4) : 0; value & kWithBone) of.trigger_bone = value & 0xFF;
    if (seen(kOwnEffect) || seen(kSignal) || seen(kHold) || seen(kCamera) || seen(kTeleport) || seen(kIntroSound) || seen(kShowProps) || seen(kSecondLook) || seen(kFaceTrack) || seen(kIntroLine)) {
        const uint32_t model = call(model_of, ctx, base, {side});
        const uint32_t movement = !model ? 0 : memory.get(model + 0x5C) ? memory.get(model + 0x5C) : memory.get(model + 0x58);
        const uint32_t list = movement ? memory.get(movement + 0x40) : 0;
        for (uint32_t i = 0, count = list ? memory.get(list + 0x14) : 0; i < count; ++i) {
            const uint32_t event = memory.get(list + 0x18 + i * 4), kind = memory.get16(event + 4), value = memory.get16(event + 6), data = memory.get(event + 8);
            if (kind == kOwnEffect) begin_effect(ctx, base, side, value < 0x8000 ? value : 0, data, action);
            if (kind == kTeleport) teleport(ctx, base, side, at, value, data);
            if (kind == kShowProps) show_props(data && memory.get(data));
            if (kind == kSecondLook && model) SetSecondLook(memory, side, model, data && memory.get(data), data ? get_float(memory, data + 4) : 0);
            if (kind == kFaceTrack) PlayFaceTrack(memory, side, data ? get_float(memory, data) : -1);
            if (kind == kIntroLine) SayIntroLine(ctx, base, side);
            if (!data) continue;
            const uint32_t number = memory.get(data);
            if (kind == kHold && value == kOfHit) hold(memory, side ^ 1, action, data);
            if (kind == kCamera && value == kOfMovement) CutClipCamera(memory, side, !number);
            if (kind == kIntroSound && clip >= 336 && clip < 346) add_sound(ctx, base, side, 1, number);  // in a fight the game does it
            if (kind != kSignal || number >= 32) continue;
            if (value < 8) signal(ctx, base, side, value, number);
            if (value == kSkillEffects || value & kWithBone) of.triggers |= 1u << number;
            if (value & kWithBone) of.trigger_bone = value & 0xFF;
        }
    }

    TickSecondLook(memory, side, call(model_of, ctx, base, {side}));

    if (of.vanishing && in_attack(action)) {
        const uint32_t fight = memory.get(battle(memory) + 0x3C), looks = memory.get(fight + 0x487C + side * 4) + 0xA40;
        base[looks + 0x58] |= 0x80, base[looks + 0x61] &= 0x7F;  // starts that effect
        --of.vanishing;
    }
}

std::span<Hook* const> MovesetEventHooks() { return all; }
