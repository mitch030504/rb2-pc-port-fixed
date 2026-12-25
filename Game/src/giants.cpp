#include "giants.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <utility>

#include "hook.h"

// All numbers are those of the original port.
namespace {

constexpr float kGiant = 2;  // the smallest hit_box of one
constexpr uint32_t kPlaces = 8, kPlaceSize = 2284, kPlaceCharacter = 8, kPlaceModel = 52, kFighters = 0x487C;

float number(const Memory& memory, uint32_t at) { return std::bit_cast<float>(memory.get(at)); }
void set_number(const Memory& memory, uint32_t at, float value) { memory.set(at, std::bit_cast<uint32_t>(value)); }

uint32_t fight_of(const Memory& memory) {
    const uint32_t battle = memory.get(0x8264C31C);
    return battle ? memory.get(battle + 60) : 0;
}
uint32_t model_in(const Memory& memory, uint32_t place) {
    const uint32_t fight = fight_of(memory);
    return fight && place < kPlaces ? memory.get(fight + place * kPlaceSize + kPlaceModel) : 0;
}
uint32_t fighter_in(const Memory& memory, uint32_t place) {
    const uint32_t fight = fight_of(memory);
    return fight && place < kPlaces ? memory.get(fight + kFighters + place * 4) : 0;
}

float hit_box(const Memory& memory, uint32_t character) {
    constexpr uint32_t kCharacters = 128, kRow = 148;
    const uint32_t fight = fight_of(memory), tables = fight ? memory.get(fight) : 0, rows = tables ? memory.get(tables + 160) : 0;
    return rows && character < kCharacters ? number(memory, tables + rows + character * kRow + 12) : 0;
}

// How high a model's waist is above its feet.
float waist(const Memory& memory, uint32_t model) {
    constexpr uint32_t kBones = 104, kTurn = 272, kNamed = 284, kMatrices = 184, kNextMatrices = 80, kWaist = 2;
    const uint32_t named = model ? memory.get(model + kNamed) : 0;
    if (!named || memory.get(named + 8) <= kWaist) return 0;
    const uint32_t bone = memory.get(memory.get(named + 16) + kWaist * 12 + 8), matrices = memory.get(model + kMatrices + memory.get(model + kTurn) % 2 * kNextMatrices);
    const float height = matrices && bone < memory.get(model + kBones) ? number(memory, matrices + bone * 64 + 52) : 0;
    return std::isfinite(height) ? height : 0;
}

// Each model that was measured, and how many times larger than usual it is (0 = not a giant). Not by place: with Tag Team the fighters of a side
// take turns in its place. The game moves its fighters on several threads.
struct Giant {
    std::atomic<uint32_t> model = 0;
    std::atomic<uint32_t> looks = 0;
    std::atomic<float> size = 0;
};
std::array<Giant, kPlaces> giants;

float giant(const Memory& memory, uint32_t place) {
    const uint32_t model = model_in(memory, place);
    const auto it = std::ranges::find_if(giants, [&](const Giant& one) { return one.model == model; });
    return model && it != giants.end() ? it->size.load() : 0;
}

// Who hits whom, for the game's functions that are not told.
struct Pair { uint32_t attacker = ~0u, victim = ~0u; };
struct Sizes { float attacker = 0, victim = 0; };
thread_local Pair pair;
thread_local Sizes sizes;          // while the game compares places of the two
thread_local bool compares = false;  // it asks for the size of the one who is hit
thread_local float lower = 0;      // how much deeper than usual a giant aims

// The size of a fighter for hits: (fighter) gives it in f1. The game has none for numbers from 100 up.
extern Hook hit_size;
void HitSize(PPCContext& __restrict ctx, uint8_t* base) {
    const uint32_t character = Memory{base}.get(ctx.r3.u32 + 36);
    const float size = compares && character > 99 ? hit_box({base}, character) : 0;
    if (size >= kGiant) ctx.f1.f64 = size;
    else hit_size.game(ctx, base);
}
Hook hit_size{0x821B2800, HitSize};

// Looks whether a fighter was hit: (fighter, message).
extern Hook hits;
void Hits(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const Pair before = std::exchange(pair, {memory.get(ctx.r3.u32 + 20), memory.get(ctx.r3.u32 + 32)});
    hits.game(ctx, base);
    pair = before;
}
Hook hits{0x821BBE20, Hits};

void compare(const Hook& function, PPCContext& ctx, uint8_t* base, Pair who) {
    const Sizes now{giant({base}, who.attacker), giant({base}, who.victim)}, before = std::exchange(sizes, now);
    if (now.attacker > 0) ctx.f1.f64 *= now.attacker * .6f;
    function.game(ctx, base);
    sizes = before;
}
// Both compare a place on the attacker, f1 wide, with the other's body: (place, direction, attacker, victim), and one without the numbers of the two.
extern Hook hits_body, hits_place;
void HitsBody(PPCContext& __restrict ctx, uint8_t* base) { compare(hits_body, ctx, base, {ctx.r5.u32, ctx.r6.u32}); }
void HitsPlace(PPCContext& __restrict ctx, uint8_t* base) { compare(hits_place, ctx, base, pair); }
Hook hits_body{0x821FAB98, HitsBody}, hits_place{0x821FA7D0, HitsPlace};

// Do two spheres touch: (place, direction, attacker's, victim's); each is a place and, at 16, how wide it is. With a giant the height does not count.
extern Hook spheres_touch;
void SpheresTouch(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t height = ctx.r5.u32 + 4, width = ctx.r6.u32 + 16;
    if ((sizes.attacker <= 0 && sizes.victim <= 0) || !ctx.r5.u32 || !ctx.r6.u32) return spheres_touch.game(ctx, base);
    const uint32_t old_height = memory.get(height), old_width = memory.get(width);
    const float mine = number(memory, height), other = number(memory, ctx.r6.u32 + 4);
    if (sizes.attacker > 0) set_number(memory, height, std::min(mine, other));
    else set_number(memory, height, std::max(mine, other)), set_number(memory, width, std::fmax(number(memory, width), sizes.victim * .4f));
    spheres_touch.game(ctx, base);
    memory.set(height, old_height), memory.set(width, old_width);
}
Hook spheres_touch{0x821FA680, SpheresTouch};

// The special ways to hit, (place, direction, attacker, victim) each. What misses with them because of a giant's size may still hit the usual way.
void hit_specially(const Hook& function, PPCContext& ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t place = ctx.r3.u32, direction = ctx.r4.u32;
    const Pair who{ctx.r5.u32, ctx.r6.u32};
    const bool before = std::exchange(compares, true);
    function.game(ctx, base);
    compares = before;
    if (ctx.r3.u32 || (giant(memory, who.attacker) <= 0 && giant(memory, who.victim) <= 0)) return;
    float reach = 0;
    if (const uint32_t fighter = fighter_in(memory, who.attacker)) {
        const uint32_t attack = memory.get(fighter + 3248), step = memory.get(fighter + 3376);
        if (attack && step <= 64) reach = number(memory, attack + step * 4 + 8);
    }
    ctx.r3.u64 = place, ctx.r4.u64 = direction, ctx.r5.u64 = who.attacker, ctx.r6.u64 = who.victim;
    ctx.f1.f64 = reach > 0 && reach < 20 ? reach : 1;
    HitsBody(ctx, base);
}
template <Hook* function>
void HitSpecially(PPCContext& __restrict ctx, uint8_t* base) { hit_specially(*function, ctx, base); }
extern Hook hit_a, hit_b, hit_c, hit_d;
Hook hit_a{0x821FADB8, HitSpecially<&hit_a>}, hit_b{0x821FB1F0, HitSpecially<&hit_b>}, hit_c{0x821FB3C0, HitSpecially<&hit_c>}, hit_d{0x821FB4E8, HitSpecially<&hit_d>};

// Move a fighter towards the other's height: (way, place of the fighter). Where the other is comes from `aim_at`: (fighter, place to write).
template <Hook* function>
void Rise(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t place = ctx.r4.u32;
    const float before = std::exchange(lower, giant(memory, place) > 0 ? 2 * waist(memory, model_in(memory, place)) : 0);
    function->game(ctx, base);
    lower = before;
}
extern Hook rise_a, rise_b, aim_at;
Hook rise_a{0x822009C0, Rise<&rise_a>}, rise_b{0x822000E8, Rise<&rise_b>};
void AimAt(PPCContext& __restrict ctx, uint8_t* base) {
    const uint32_t to = ctx.r4.u32;
    aim_at.game(ctx, base);
    if (to && lower > 0) set_number({base}, to + 4, number({base}, to + 4) - lower);
}
Hook aim_at{0x821B27A8, AimAt};

struct Point {
    float x, y, z;
    static Point at(const Memory& memory, uint32_t from) { return {number(memory, from), number(memory, from + 4), number(memory, from + 8)}; }
    void put(const Memory& memory, uint32_t to) const { set_number(memory, to, x), set_number(memory, to + 4, y), set_number(memory, to + 8, z); }
};
float apart(const Point& a, const Point& b) { return std::hypot(b.x - a.x, b.z - a.z); }  // without the height
float pitch(const Point& from, const Point& to) { return std::atan2(to.y - from.y, apart(from, to)); }

// The camera of a fight: (camera, place for the eye, place for what it looks at, ...). Only the call for the camera itself counts, not the trials.
extern Hook place_camera;
void PlaceCamera(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t camera = ctx.r3.u32, eye_at = ctx.r4.u32, target_at = ctx.r5.u32;
    place_camera.game(ctx, base);
    if (!target_at || eye_at != camera + 128) return;
    const uint32_t own = memory.get(camera + 4), other = memory.get(camera + 8);
    const bool is_giant = giant(memory, own) > 0;
    if (!is_giant && giant(memory, other) <= 0) return;

    Point eye = Point::at(memory, eye_at), target = Point::at(memory, target_at);
    float up = pitch(eye, target) + .06f;
    const float distance = apart(eye, target);
    if (!(distance > 1e-4f)) return;
    const float back = (is_giant ? 8 : 5) / distance, raise = is_giant ? 4 : 1, x = (eye.x - target.x) * back, z = (eye.z - target.z) * back;
    eye = {eye.x + x, eye.y + raise, eye.z + z}, target = {target.x + x, target.y + raise, target.z + z};
    eye.put(memory, eye_at), target.put(memory, target_at);
    if (!is_giant) {
        // Looks up at the giant, as long as the own fighter stays in the picture.
        const uint32_t me = fighter_in(memory, own), them = fighter_in(memory, other);
        if (!me || !them) return;
        const Point feet = Point::at(memory, me + 48), giants_feet = Point::at(memory, them + 48);
        const float middle = giants_feet.y + waist(memory, model_in(memory, other)) * .8f, to_giant = apart(eye, giants_feet);
        if (!(to_giant > .5f) || !std::isfinite(middle)) return;
        const float to_me = std::atan2(feet.y + 1 - eye.y, std::max(apart(eye, feet), .5f));
        up = std::atan2(middle - eye.y, to_giant);
        if (std::isfinite(to_me)) up = std::clamp(up, to_me - .28f, to_me + .28f);
        up = std::clamp(up, -.25f, .55f);
    }
    if (!std::isfinite(up)) return;
    const float length = std::hypot(distance, target.y - eye.y), along = std::cos(up) * length / distance;
    Point{eye.x + (target.x - eye.x) * along, eye.y + std::sin(up) * length, eye.z + (target.z - eye.z) * along}.put(memory, target_at);
}
Hook place_camera{0x8219F890, PlaceCamera};

Hook* const all[] = {&hit_size, &hits, &hits_body, &hits_place, &spheres_touch, &hit_a, &hit_b, &hit_c, &hit_d, &rise_a, &rise_b, &aim_at, &place_camera};

}  // namespace

void MeasureGiant(const Memory& memory, uint32_t model) {
    constexpr uint32_t kLooks = 30, kTurnedBones = 1832, kTurn = 1828;
    for (uint32_t place = 0; place < kPlaces; ++place) {
        if (model_in(memory, place) != model) continue;
        // Its own row, or the row of a model that is in no place any more. There is always one, because there are as many rows as places.
        auto row = std::ranges::find_if(giants, [&](const Giant& one) { return one.model == model; });
        if (row == giants.end()) row = std::ranges::find_if(giants, [&](const Giant& one) {
            for (uint32_t other = 0; other < kPlaces; ++other)
                if (one.model && model_in(memory, other) == one.model) return false;
            return true;
        });
        if (row == giants.end()) return;
        Giant& it = *row;
        const uint32_t character = memory.get(fight_of(memory) + place * kPlaceSize + kPlaceCharacter);
        if (!(hit_box(memory, character) >= kGiant)) {
            it.size = 0;
            return;
        }
        if (it.model != model) it.size = 0, it.looks = 0, it.model = model;
        // While the fighter comes in it may bow, so the largest of the first pictures counts.
        if (it.looks < kLooks) ++it.looks, it.size = std::max(it.size.load(), std::clamp(waist(memory, model) / .9f, 2.f, 10.f));
        // Its head and neck do not turn to the other: the game would bend them down to its own feet.
        if (const uint32_t bones = memory.get(model + kTurnedBones)) {
            for (uint32_t at = 0; at <= 32; at += 4) memory.set(bones + at, 0);
            memory.set(bones + 44, ~0u);
        }
        if (const uint32_t turn = memory.get(model + kTurn)) memory.set(turn, 0);
        return;
    }
}

bool IsGiant(const Memory& memory, uint32_t place) { return giant(memory, place) > 0; }

std::span<Hook* const> GiantHooks() { return all; }
