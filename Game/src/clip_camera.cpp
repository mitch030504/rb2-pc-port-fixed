#include "clip_camera.h"

#include <algorithm>
#include <array>
#include <chrono>

#include "hook.h"
#include "space_film.h"
#include "world_draw.h"

// The game follows the camera in a movement only where it plays its own films. The original port does it for every movement that has one.
namespace {

struct Camera {
    static constexpr uint32_t kSide = 4, kMode = 0x58, kShake = 0x130;
    static constexpr uint32_t kFollows = 3, kInMovement = 5;  // modes
};
constexpr uint32_t kFilmSide = 0x8264C340;  // whose movement has the camera in mode 5
constexpr uint32_t kIntroPhase = 0x2C;

Hook shake_of{0x821A1BA0, nullptr};  // (result, second result, shake)
Hook view_of{0x8219E018, nullptr};   // (camera)

int64_t now() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

int32_t forced = -1;                    // the side whose movement is taken now
uint32_t cuts[2] = {};                  // the cameras that a movement gave back to the game
int64_t in_attack[2] = {-1000, -1000};  // when an attack last had one
struct {
    uint32_t phase = 0;
    int64_t tick = -1000, line_over = 0;
    bool with_camera = false, line = false, now = false;
} intro;

uint32_t get_fight(const Memory& memory) {
    const uint32_t battle = memory.get(0x8264C31C);
    return battle ? memory.get(battle + 0x3C) : 0;
}

// The camera in what a side does now, or 0.
uint32_t camera_of(const Memory& memory, uint32_t side) {
    const uint32_t fight = side < 2 ? get_fight(memory) : 0, model = fight ? memory.get(fight + side * 2284 + 0x34) : 0;
    const uint32_t movement = !model ? 0 : memory.get(model + 0x5C) ? memory.get(model + 0x5C) : memory.get(model + 0x58);
    const uint32_t cameras = movement ? memory.get(movement + 0x3C) : 0, first = cameras ? memory.get(cameras) : 0, camera = first ? memory.get(first + 0x30) : 0;
    return camera && memory.get(camera + 0x20) ? camera : 0;
}
bool is_cut(const Memory& memory, uint32_t side) {
    if (side < 2 && cuts[side] && camera_of(memory, side) != cuts[side]) cuts[side] = 0;  // another movement by now
    return side < 2 && cuts[side];
}

// The game shakes its camera in every mode but this one. Its own functions for that need where the camera looks, which a movement does not leave behind.
void shake(const PPCContext& ctx, uint8_t* base, uint32_t camera) {
    constexpr uint32_t kFrom = 0x80, kAt = 0x90;                         // of the camera
    constexpr uint32_t kIntoView = 0x10, kAxes = 0x50, kEye = 0x80;      // of the view: a matrix, and the one back
    const Memory memory{base};
    const uint32_t save = memory.get(0x8264C2B8), record = save ? memory.get(save) : 0;
    if (!record || !(memory.get(record + 24032) >> 31)) return;  // off in the options
    PPCContext own = ctx;
    own.r1.u64 -= 512;
    const uint32_t moved = own.r1.u32 + 256;
    set_vec(memory, moved, {});
    call(shake_of, own, base, {moved, moved + 16, camera + Camera::kShake});
    const float right = get_float(memory, moved), up = get_float(memory, moved + 4);
    const uint32_t view = right == 0 && up == 0 ? 0 : call(view_of, own, base, {camera});
    if (!view) return;
    Vec axes[3];
    for (uint32_t i = 0; i < 3; ++i) axes[i] = get_vec(memory, view + kAxes + i * 16);
    // The eye moves, and still looks at the same point three metres ahead.
    const Vec old_eye = get_vec(memory, view + kEye), eye = old_eye + axes[0] * right + axes[1] * up;
    const Vec ahead = dot(get_vec(memory, camera + kAt) - get_vec(memory, camera + kFrom), axes[2]) < 0 ? axes[2] * -1 : axes[2];
    const Vec to = normalized(old_eye + ahead * 3 - eye), across = cross(ahead, to);
    const float cosine = dot(ahead, to);
    if (!(cosine > 0)) return;
    set_vec(memory, view + kEye, eye);
    for (uint32_t i = 0; i < 3; ++i) {
        const Vec axis = axes[i] * cosine + cross(across, axes[i]) + across * (dot(across, axes[i]) / (1 + cosine));
        const float column[4]{axis.x, axis.y, axis.z, -dot(axis, eye)};
        set_vec(memory, view + kAxes + i * 16, axis);
        for (uint32_t row = 0; row < 4; ++row) set_float(memory, view + kIntoView + row * 16 + i * 4, column[row]);
    }
}

extern Hook camera_tick;
void CameraTick(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t camera = ctx.r3.u32, mode = memory.get(camera + Camera::kMode), of = memory.get(camera + Camera::kSide);
    const auto run = [&](uint32_t as) {
        PPCContext own = ctx;
        memory.set(camera + Camera::kMode, as);
        camera_tick.game(own, base);
        memory.set(camera + Camera::kMode, mode);
    };
    if (mode == Camera::kInMovement) return is_cut(memory, memory.get(kFilmSide)) ? run(Camera::kFollows) : camera_tick.game(ctx, base);
    if (mode > 6) return camera_tick.game(ctx, base);
    bool cut = false;
    for (const uint32_t side : {of, 0u, 1u}) {
        if (is_cut(memory, side)) {
            cut = true;
            continue;
        }
        if (!camera_of(memory, side)) continue;
        if (intro.phase - 1 < 4 && now() - intro.tick < 200) intro.with_camera = true;
        const uint32_t was = memory.get(kFilmSide), who = fighter(memory, side);
        if (who && memory.get(who + 0xB90) - 0xA5 < 7) in_attack[side] = now();
        memory.set(kFilmSide, side);
        forced = int32_t(side);
        run(Camera::kInMovement);
        forced = -1;
        memory.set(kFilmSide, was);
        return shake(ctx, base, camera);
    }
    // The movement of an intro is over before its line is: the camera stays where it was.
    if (!cut && intro.with_camera && intro.phase - 1 < 4 && now() - intro.tick < 200) return;
    camera_tick.game(ctx, base);
}
Hook camera_tick{0x821A1438, CameraTick};

// Where a fighter stands and how it is turned: (result, side). The camera is beside the fighter whose movement it is in.
template <Hook* hook>
void OfFighter(PPCContext& __restrict ctx, uint8_t* base) {
    if (forced >= 0) ctx.r4.u64 = uint32_t(forced);
    hook->game(ctx, base);
}
extern Hook place_of, turn_of;
Hook place_of{0x8218FB30, OfFighter<&place_of>}, turn_of{0x8218FBA8, OfFighter<&turn_of>};

// Whether a film runs. Here it is asked for the auras, which are not drawn in one.
extern Hook in_film;
void InFilm(PPCContext& __restrict ctx, uint8_t* base) {
    constexpr uint32_t kForAuras = 0x821A5000;
    const bool for_auras = ctx.lr == kForAuras;
    in_film.game(ctx, base);
    if (for_auras && !ctx.r3.u32 && now() - std::max(in_attack[0], in_attack[1]) < 150) ctx.r3.u64 = 1;
}
Hook in_film{0x8218F690, InFilm};

// The intro: (intro). And whether one of its lines has been said: (line).
extern Hook intro_tick, line_over;
void IntroTick(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t at = ctx.r3.u32;
    intro.now = true;
    intro_tick.game(ctx, base);
    intro.now = false;
    const uint32_t phase = memory.get(at + kIntroPhase);
    if (phase != intro.phase) {
        if (phase == 2 || phase >= 4) intro.with_camera = false;
        intro.line = false, intro.line_over = 0;
    }
    intro.phase = phase, intro.tick = now();
}
Hook intro_tick{0x82230610, IntroTick};
void LineOver(PPCContext& __restrict ctx, uint8_t* base) {
    line_over.game(ctx, base);
    if (!intro.now || !intro.with_camera) return;
    if (!ctx.r3.u32) {
        intro.line = true;
    } else if (intro.line) {  // a second more
        if (!intro.line_over) intro.line_over = now();
        if (now() - intro.line_over < 1000) ctx.r3.u64 = 0;
    }
}
Hook line_over{0x822706B8, LineOver};

extern Hook draw_fighters;
void DrawFighters(PPCContext& __restrict ctx, uint8_t* base) {
    constexpr uint32_t kDrawn = 0xB10;
    const Memory memory{base};
    std::array<uint32_t, 2> hidden{};
    for (uint32_t side = 0; side < 2; ++side) {
        const uint32_t looks = IsHiddenByCamera(memory, side) || SpaceFilmRuns() ? memory.get(get_fight(memory) + 0x487C + side * 4) : 0;
        if (looks && (base[looks + kDrawn] & 2)) hidden[side] = looks, base[looks + kDrawn] &= uint8_t(~2);
    }
    draw_fighters.game(ctx, base);
    for (const uint32_t looks : hidden)
        if (looks) base[looks + kDrawn] |= 2;
}
Hook draw_fighters{0x8226C208, DrawFighters};

Hook* const all[] = {&shake_of, &view_of, &camera_tick, &place_of, &turn_of, &in_film, &intro_tick, &line_over, &draw_fighters};

}  // namespace

std::span<Hook* const> ClipCameraHooks() { return all; }

void CutClipCamera(const Memory& memory, uint32_t side, bool cut) {
    if (side < 2) cuts[side] = cut ? camera_of(memory, side) : 0;
}

bool IsHiddenByCamera(const Memory& memory, uint32_t side) {
    if (side > 1 || !get_fight(memory) || now() - in_attack[side ^ 1] >= 60) return false;
    const uint32_t other = fighter(memory, side ^ 1), own = fighter(memory, side);
    if (!other || !own) return false;
    const uint32_t step = memory.get(other + 0x9BC);
    const auto attacks = [&](uint32_t who) { return memory.get(who + 0xB90) - 0xA5 < 7; };
    return attacks(other) && !attacks(own) && step < 15 && step % 5 < 2;
}
