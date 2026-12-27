#include "photo_mode.h"

#include <array>
#include <chrono>
#include <cstdio>
#include <numbers>
#include <string>
#include <tuple>
#include <utility>

#include "pad.h"
#include "pc_menu.h"
#include "planet_destruction.h"
#include "space_film.h"
#include "tag_team.h"
#include "world_draw.h"

// The camera and the projection of the running fight, or zeros.
static std::pair<uint32_t, uint32_t> camera_of_fight(const Memory& memory) {
    const uint32_t fight = battle(memory), owner = fight ? memory.get(fight + 0x40) : 0;
    return owner ? std::pair{memory.get(owner + 0x1C), memory.get(owner + 0x20)} : std::pair{0u, 0u};
}

std::optional<View> ReadView(const Memory& memory) {
    const auto [camera, projection] = camera_of_fight(memory);
    if (!camera || !projection) return std::nullopt;
    const float aspect = get_float(memory, projection + 0xB8);
    return View{get_vec(memory, camera + 0x90), get_vec(memory, camera + 0xA0), get_float(memory, camera + 0xC0), get_float(memory, projection + 0xB4), aspect > .1f && aspect < 10 ? aspect : 16 / 9.f};
}

void WriteView(const Memory& memory, const View& view) {
    const auto [camera, projection] = camera_of_fight(memory);
    if (!camera || !projection) return;
    set_vec(memory, camera + 0x90, view.eye), set_vec(memory, camera + 0xA0, view.target), set_float(memory, camera + 0xC0, view.roll), memory.set(camera + 0xD0, 1);
    set_float(memory, projection + 0xB4, view.fov), memory.set(projection + 0xB0, 1);
    const uint32_t renderer = memory.get(0x8264C9D0);
    if (memory.get(renderer + 0x6B0) == camera) memory.base[renderer + 0x62F] = 1, memory.set(renderer + 0x694, memory.get(renderer + 0x694) | 2);
    if (memory.get(renderer + 0x6B4) == projection) memory.base[renderer + 0x62F] = 1, memory.set(renderer + 0x694, memory.get(renderer + 0x694) | 4);
}

namespace {

constexpr float kPi = std::numbers::pi_v<float>;

enum Row { kCamera, kPart, kSpeed, kRoll, kEffects, kDepth, kFocus, kBlur, kBrightness, kTint, kRim, kShadows, kSun, kFace, kExpression, kEyes, kMouth, kPupils, kRows };
struct Range {
    const char* name;
    int low, high, normal;
};
// Roll and the focus distance move while the button is held, the others in steps.
constexpr Range kRanges[kRows] = {{"Camera", 0, 2, 0}, {"Turn around", 0, 2, 1}, {"Speed", 0, 2, 0}, {"Roll", 0, 0, 0}, {"Effects", 0, 1, 0}, {"Depth of Field", 0, 1, 0}, {"Focus Distance", 0, 0, 0},
    {"Blur", 1, 5, 3}, {"Brightness", -7, 10, 0}, {"Tint", 0, 5, 0}, {"Rim Light", 0, 10, 0}, {"Shadows", -1, 10, -1}, {"Sun Angle", -11, 12, 0},
    {"Face of", 0, 1, 0}, {"Expression", -1, 98, -1}, {"Eyes", -1, 10, -1}, {"Mouth", -1, 12, -1}, {"Pupils", -1, 3, -1}};
constexpr const char* kCameras[] = {"Free", "Around player 1", "Around player 2"};
constexpr struct { const char* name; uint32_t bone; } kParts[] = {{"Head", 7}, {"Chest", 4}, {"Waist", 2}};
constexpr const char* kSpeeds[] = {"Normal", "Slow", "Fast"};
constexpr struct { const char* name; Vec rgb; } kTints[] = {{"Normal", {1, 1, 1}}, {"Warm", {1.12f, .98f, .82f}}, {"Cool", {.85f, .95f, 1.12f}}, {"Sunset", {1.15f, .84f, .68f}}, {"Night", {.55f, .62f, .86f}}, {"Mono", {.9f, .9f, .9f}}};

Vec direction(float yaw, float pitch) { return {std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch)}; }
float turned(float angle) { return std::remainder(angle, 2 * kPi); }

// What a fighter's model keeps about its face: eyes and mouth have 9 numbers each (now, wanted, seconds to change, ..., 1 = begins), the rest say which pictures are used.
constexpr uint32_t kEyesAt = 732, kMouthAt = 768, kSpeaksAt = 1188, kEyePictures = 1084;
constexpr auto kFaceWords = [] {
    // Not what eyes and mouth are now: the game changes them only when they are to be something else.
    std::array<uint32_t, 25> at{448, 452, 456, 1172, 1180, kSpeaksAt, 1196, 1200, 1204};
    for (uint32_t i = 0; i < 8; ++i) at[9 + i] = kEyesAt + 4 + i * 4, at[17 + i] = kMouthAt + 4 + i * 4;
    return at;
}();
Hook set_expression{0x8218FE58, nullptr}, move_models{0x82196D78, nullptr}, dress_models{0x82196F88, nullptr};

class PhotoMode {
public:
    // Pads are read before tick in every frame.
    bool pad(uint32_t user, uint8_t* state, bool fight) {
        if (user >= back_.size()) return false;
        if (!state) {
            back_[user] = false;
            if (user == 0) input_ = {};
            return false;
        }
        const uint32_t held = pad::held(state);
        if (active_) {
            if (user == 0) {
                input_.pressed |= held & ~input_.held, input_.held = held;
                const auto stick = [&](int first, float dead) {
                    const float x = float(pad::axis(state, first)) / 32767, y = float(pad::axis(state, first + 1)) / 32767, size = std::hypot(x, y);
                    const float much = clamp01((size - dead) / (1 - dead));
                    return size > dead ? std::pair{x / size * much * much, y / size * much * much} : std::pair{0.f, 0.f};
                };
                const auto trigger = [&](int at) { return clamp01(float(state[at] - pad::kPressed) / float(255 - pad::kPressed)); };
                std::tie(input_.left_x, input_.left_y) = stick(0, .24f), std::tie(input_.right_x, input_.right_y) = stick(2, .26f);
                input_.up = trigger(7) - trigger(6);
            }
            pad::clear(state);
            return true;
        }
        kept_[user] &= held;  // held when it ended: the game gets these only after they were released
        if (kept_[user]) return pad::clear(state), true;
        // Back works when it is let go, because Back and Start open PC Settings.
        if (held & pad::kBack) back_[user] = !(held & pad::kStart) && (back_[user] || !back_held_[user]);
        else if (std::exchange(back_[user], false) && fight) {
            if (!training_) hide_hud_ = !hide_hud_;
            else if (user == 0) enter_ = true;
        }
        back_held_[user] = held & pad::kBack;
        if (training_) pad::set_buttons(state, pad::buttons(state) & ~pad::kBack);
        return false;
    }

    // At the start of a frame, before the fight goes on.
    void tick(const PPCContext& ctx, const Memory& memory, uint32_t program) {
        world_ = memory.get(program + 0x6C);
        steps_ = false;
        const uint32_t fight = battle(memory), rules = memory.get(0x8264C39C);
        training_ = fight && rules && memory.get(rules + 12) == 8;
        if (fight != battle_) battle_ = fight, active_ = hide_hud_ = false, depth_ = 0;  // what is remembered went with that fight
        const auto time = std::chrono::steady_clock::now();
        const float seconds = std::clamp(std::chrono::duration<float>(time - time_).count(), 0.f, .05f);
        time_ = time;
        if (std::exchange(enter_, false) && training_ && !active_) enter(memory);
        if (!active_) return;
        const uint32_t pressed = std::exchange(input_.pressed, 0);
        if (!training_ || pressed & (pad::kB | pad::kBack)) return leave(memory);
        steps_ = pressed & pad::kX;
        if (pressed & pad::kY) hide_menu_ = !hide_menu_;
        if (pressed & kLeftStick) change(ctx, memory, kSpeed, 1);
        if (!hide_menu_) choose(ctx, memory, pressed, seconds);
        move(memory, seconds);
        write(memory);
        set_depth(memory);
        show_faces(ctx, memory);
        if (!hide_menu_) show();
    }

    // After the game has worked out a model's face. The eyes' textures have a picture for each kind of pupils: how many at 48, which one at 72.
    void set_pupils(const Memory& memory, uint32_t at) const {
        if (!active_) return;
        for (uint32_t side = 0; side < 2; ++side)
            if (const int pupils = faces_[side].chosen[3]; pupils >= 0 && model(memory, side) == at)
                for (uint32_t i = 0, count = memory.get(at + kEyePictures); i < count; ++i) {
                    const uint32_t eye = memory.get(at + kEyePictures + 4 + i * 4);
                    memory.set(eye + 72, std::min(uint32_t(pupils), std::max(memory.get(eye + 48), 1u) - 1));
                }
    }

    void write(const Memory& memory) const {
        if (!active_) return;
        WriteView(memory, now_);
    }

    void see(const Camera& camera) {
        if (active_) return;
        const float yaw = std::atan2(camera.forward.x, camera.forward.z);
        const Vec level{std::cos(yaw), 0, -std::sin(yaw)}, right = normalized(camera.to_x);
        seen_ = {camera.eye, camera.eye + camera.forward, std::atan2(dot(right, cross(camera.forward, level)), dot(right, level)), 2 * std::atan2(length(camera.to_w), length(camera.to_x)) * 180 / kPi};
    }

    bool active() const { return active_; }
    bool stops(uint32_t world) const { return active_ && !steps_ && world == world_; }
    bool hides_hud() const { return active_ || hide_hud_; }
    bool hides_effects() const { return active_ && value_[kEffects]; }

    // Changes one of a material's constants, named by a number made from its name.
    void light(const Memory& memory, uint32_t name, uint32_t at, uint32_t size) const {
        const auto scale = [&](const Vec& by) { set_float(memory, at, get_float(memory, at) * by.x), set_float(memory, at + 4, get_float(memory, at + 4) * by.y), set_float(memory, at + 8, get_float(memory, at + 8) * by.z); };
        constexpr uint32_t kLastColorScale = 0x0A03E311, kShadowColor = 0x3BCECF44, kRimLight = 0x0A2A5394, kToonDark = 0x013BBE6D, kDirection = 0x106D4FE3, kRockLight = 0x2733EB9D, kSkyLight = 0x3437F8C0;
        if ((name == kLastColorScale || name == kShadowColor) && size >= 12) scale(kTints[value_[kTint]].rgb * (1 + .1f * float(value_[kBrightness])));
        else if (name == kRimLight && value_[kRim] && size >= 16) {
            for (uint32_t i = 0; i < 3; ++i) set_float(memory, at + i * 4, .12f * float(value_[kRim]));
            if (get_float(memory, at + 12) == 0) set_float(memory, at + 12, 2);
        } else if (name == kToonDark && value_[kShadows] >= 0 && size >= 4) set_float(memory, at, .1f * float(value_[kShadows]));
        else if ((name == kDirection || name == kRockLight || name == kSkyLight) && value_[kSun] && size >= 12) {
            // shortcut: turns the light on the stage only, the fighters' own comes from somewhere else: look for it when players miss it
            const float angle = float(value_[kSun]) * kPi / 12, c = std::cos(angle), s = std::sin(angle), x = get_float(memory, at), z = get_float(memory, at + 8);
            set_float(memory, at, x * c + z * s), set_float(memory, at + 8, z * c - x * s);
        }
    }

private:
    static constexpr uint32_t kLeftStick = 0x40;

    struct {
        uint32_t held = 0, pressed = 0;
        float left_x = 0, left_y = 0, right_x = 0, right_y = 0, up = 0;
    } input_;
    std::array<bool, 4> back_{}, back_held_{};
    std::array<uint32_t, 4> kept_{};
    bool training_ = false, enter_ = false, active_ = false, steps_ = false, hide_menu_ = false, hide_hud_ = false, stepped_ = false;
    uint32_t world_ = 0, battle_ = 0;
    std::chrono::steady_clock::time_point time_;

    View seen_, before_, start_, now_;  // before_ is what the game gets back
    float yaw_ = 0, pitch_ = 0, distance_ = 1, height_ = 0;  // round a player: from the player to the camera
    float speeds_[6]{};
    int row_ = 0;
    std::array<int, kRows> value_{};
    float focus_ = 3, repeat_ = 0;
    uint32_t depth_ = 0;  // the game's settings for it, while they are changed
    std::array<uint32_t, 8> old_depth_{};

    struct Face {
        std::array<int, 4> chosen{-1, -1, -1, -1};  // expression, eyes, mouth, pupils
        std::array<uint32_t, kFaceWords.size()> before{};
        bool changed = false;
    };
    std::array<Face, 2> faces_;
    int settle_ = 0;  // frames in which the still models are worked out again

    int& value(int row) { return row >= kExpression ? faces_[size_t(value_[kFace])].chosen[size_t(row - kExpression)] : value_[size_t(row)]; }
    int value(int row) const { return const_cast<PhotoMode*>(this)->value(row); }

    static uint32_t model(const Memory& memory, uint32_t side) {
        const uint32_t part = memory.get(battle(memory) + 0x3C);
        return part ? memory.get(part + side * 2284 + 52) : 0;
    }

    static void restore_face(const Memory& memory, uint32_t at, const Face& face) {
        for (size_t i = 0; i < kFaceWords.size(); ++i) memory.set(at + kFaceWords[i], face.before[i]);
        memory.set(at + kEyesAt + 28, 1), memory.set(at + kMouthAt + 28, 1);
    }

    void set_face(const PPCContext& ctx, const Memory& memory, uint32_t side) {
        Face& face = faces_[side];
        const uint32_t at = model(memory, side);
        if (!at) return;
        const auto [expression, eyes, mouth, pupils] = face.chosen;  // the pupils: set_pupils
        if (!face.changed)
            for (size_t i = 0; i < kFaceWords.size(); ++i) face.before[i] = memory.get(at + kFaceWords[i]);
        face.changed = true, settle_ = 20;
        restore_face(memory, at, face);
        memory.set(at + kSpeaksAt, 0);
        if (expression >= 0) {
            PPCContext own = ctx;
            own.f1.f64 = 0;
            call(set_expression, own, memory.base, {side, uint32_t(expression)});
        }
        const auto part = [&](uint32_t where, int which) {
            if (which >= 0) memory.set(at + where + 4, uint32_t(which)), memory.set(at + where + 8, 0), memory.set(at + where + 28, 1);
        };
        part(kEyesAt, eyes), part(kMouthAt, mouth);
    }

    // The fight stands still, so a new face needs its models to be worked out again.
    void show_faces(const PPCContext& ctx, const Memory& memory) {
        if (stepped_)
            for (uint32_t side = 0; side < 2; ++side)  // the fight may have changed the face: what it is now is what comes back
                if (std::exchange(faces_[side].changed, false) && std::ranges::any_of(faces_[side].chosen, [](int which) { return which >= 0; })) set_face(ctx, memory, side);
        stepped_ = steps_;
        if (steps_ || settle_ <= 0) return;
        --settle_;
        const uint32_t part = memory.get(battle_ + 0x3C);
        call(move_models, ctx, memory.base, {part}), call(dress_models, ctx, memory.base, {part});
    }

    void enter(const Memory& memory) {
        const auto view = ReadView(memory);
        if (!view) return;
        before_ = *view;
        const auto good = [](const View& view) { return view.fov > 1 && view.fov < 170 && length(view.eye) < 1e6f && length(view.target) < 1e6f; };
        if (!good(before_)) return;
        start_ = before_;
        if (good(seen_)) start_ = seen_, start_.target = seen_.eye + (seen_.target - seen_.eye) * std::max(length(before_.target - before_.eye), .4f);
        for (int i = 0; i < kRows; ++i) value_[size_t(i)] = kRanges[i].normal;
        faces_ = {}, settle_ = 0, stepped_ = false;
        active_ = true, hide_menu_ = false, input_ = {}, row_ = 0, focus_ = 3;
        reset_camera(memory);
    }

    void leave(const Memory& memory) {
        WriteView(memory, before_);
        value_[kDepth] = 0, set_depth(memory);
        for (uint32_t side = 0; side < 2; ++side)
            if (const uint32_t at = model(memory, side); at && faces_[side].changed) restore_face(memory, at, faces_[side]);
        active_ = false;
        kept_.fill(~0u);
    }

    void reset_camera(const Memory& memory) {
        now_ = start_, now_.fov = std::clamp(now_.fov, 5.f, 120.f);
        std::ranges::fill(speeds_, 0.f);
        look_from_here(memory);
    }

    // Where a part of a fighter's body is.
    Vec part(const Memory& memory, uint32_t player, uint32_t bone) const {
        const uint32_t at = model(memory, player), names = at ? memory.get(at + 284) : 0;
        if (names && bone < memory.get(names + 8))
            if (const uint32_t number = memory.get(memory.get(names + 16) + bone * 12 + 8); number < memory.get(at + 104)) {
                const uint32_t matrix = at + 112 + memory.get(at + 272) % 2 * 80, place = memory.get(matrix + 72) + number * 64 + 48;
                const Vec in_model = get_vec(memory, place);
                Vec result = get_vec(memory, matrix + 48);
                for (uint32_t axis = 0; axis < 3; ++axis) result = result + get_vec(memory, matrix + axis * 16) * (axis == 0 ? in_model.x : axis == 1 ? in_model.y : in_model.z);
                return result;
            }
        const uint32_t there = fighter(memory, player);
        return there ? get_vec(memory, there + 0x30) + Vec{0, 1.2f, 0} : now_.target;
    }

    Vec centre(const Memory& memory) const { return part(memory, uint32_t(value_[kCamera] - 1), kParts[value_[kPart]].bone); }

    void look_from_here(const Memory& memory) {
        const Vec look = value_[kCamera] ? now_.eye - centre(memory) : now_.target - now_.eye;
        distance_ = std::max(length(look), .4f), height_ = 0;
        yaw_ = std::atan2(look.x, look.z), pitch_ = std::asin(std::clamp(look.y / distance_, -1.f, 1.f));
    }

    void focus_nearest(const Memory& memory) {
        focus_ = 200;
        for (uint32_t player = 0; player < 2; ++player)
            if (fighter(memory, player)) focus_ = std::min(focus_, length(part(memory, player, kParts[0].bone) - now_.eye));
        focus_ = std::max(focus_, .3f);
    }

    void change(const PPCContext& ctx, const Memory& memory, int row, int by) {
        const auto& range = kRanges[row];
        int& value = this->value(row);
        const bool round = row != kBrightness && row != kRim && row != kShadows && row != kBlur;
        value += by;
        if (value > range.high) value = round ? range.low : range.high;
        if (value < range.low) value = round ? range.high : range.low;
        if (row == kCamera || row == kPart) look_from_here(memory);
        if (row == kDepth && value) focus_nearest(memory);
        if (row >= kExpression) set_face(ctx, memory, uint32_t(value_[kFace]));
    }

    void choose(const PPCContext& ctx, const Memory& memory, uint32_t pressed, float seconds) {
        constexpr uint32_t kArrows = pad::kUp | pad::kDown | pad::kLeft | pad::kRight;
        if (pressed & kArrows) repeat_ = .4f;
        else if (input_.held & kArrows && (repeat_ -= seconds) <= 0) pressed |= input_.held & kArrows, repeat_ = .1f;
        if (pressed & pad::kDown) row_ = (row_ + 1) % kRows;
        if (pressed & pad::kUp) row_ = (row_ + kRows - 1) % kRows;
        const auto side = [](uint32_t buttons) { return (buttons & pad::kRight ? 1 : 0) - (buttons & pad::kLeft ? 1 : 0); };
        const float held = float(side(input_.held)) * seconds;
        if (row_ == kRoll) now_.roll = turned(now_.roll + .7f * held);
        else if (row_ == kFocus) focus_ = std::clamp(focus_ * std::exp(.9f * held), .3f, 200.f);
        else if (const int by = side(pressed)) change(ctx, memory, row_, by);
        if (pressed & pad::kA) {
            if (row_ == kCamera) reset_camera(memory);
            else if (row_ == kRoll) now_.roll = 0;
            else if (row_ == kFocus) focus_nearest(memory);
            else change(ctx, memory, row_, kRanges[row_].normal - value(row_));
        }
    }

    void move(const Memory& memory, float seconds) {
        const auto& in = input_;
        const float zoom = float((in.held & pad::kLB ? 1 : 0) - (in.held & pad::kRB ? 1 : 0)), wanted[6] = {in.left_x, in.left_y, in.right_x, in.right_y, in.up, zoom};
        for (int i = 0; i < 6; ++i) speeds_[i] += (wanted[i] - speeds_[i]) * (1 - std::exp(-seconds / .12f));
        const auto [left_x, left_y, right_x, right_y, up, wide] = speeds_;
        const float speed = value_[kSpeed] == 1 ? .25f : value_[kSpeed] == 2 ? 3.f : 1.f;
        now_.fov = std::clamp(now_.fov * std::exp(wide * .8f * seconds), 5.f, 120.f);
        const auto tilt = [&](float by) { pitch_ = std::clamp(pitch_ + by * seconds, -1.53f, 1.53f); };
        if (value_[kCamera]) {
            yaw_ = turned(yaw_ - (left_x + right_x) * 1.56f * seconds), tilt(-right_y * 1.3f);
            distance_ = std::clamp(distance_ * std::exp(-left_y * .9f * speed * seconds), .4f, 60.f);
            height_ = std::clamp(height_ + up * .8f * speed * seconds, -3.f, 3.f);
            now_.target = centre(memory) + Vec{0, height_, 0}, now_.eye = now_.target + direction(yaw_, pitch_) * distance_;
        } else {
            const float turn = 1.3f * std::clamp(now_.fov / 60, .1f, 2.f);
            yaw_ = turned(yaw_ + right_x * turn * seconds), tilt(right_y * turn);
            const Vec forward = direction(yaw_, pitch_), right{std::cos(yaw_), 0, -std::sin(yaw_)};
            now_.eye = now_.eye + (forward * left_y + right * left_x + Vec{0, up, 0}) * (3 * speed * seconds);
            now_.target = now_.eye + forward * distance_;
        }
    }

    // The game's own depth of field.
    void set_depth(const Memory& memory) {
        if (value_[kDepth] && !depth_) {
            const uint32_t picture = memory.get(0x8264C2C4);
            if (!picture || !memory.get(picture + 0x128)) return;
            depth_ = picture, old_depth_[7] = memory.get(picture + 0x11C);
            for (uint32_t i = 0; i < 7; ++i) old_depth_[i] = memory.get(memory.get(picture + 0x128) + 0x20 + i * 4);
        }
        if (!depth_) return;
        const uint32_t at = memory.get(depth_ + 0x128) + 0x20;
        if (value_[kDepth]) {
            const float room = .6f * focus_ / float(value_[kBlur]);
            memory.set(depth_ + 0x11C, 1), set_float(memory, at, std::max(focus_ - room, .05f)), set_float(memory, at + 4, focus_ + room);
        } else {
            memory.set(depth_ + 0x11C, old_depth_[7]);
            for (uint32_t i = 0; i < 7; ++i) memory.set(at + i * 4, old_depth_[i]);
            depth_ = 0;
        }
    }

    void show() const {
        PhotoMenu menu{{}, row_, value_[kCamera] != 0};
        for (int row = 0; row < kRows; ++row) {
            const int value = this->value(row);
            char text[32];
            std::snprintf(text, sizeof text, "%d", value);
            if (row == kCamera) std::snprintf(text, sizeof text, "%s", kCameras[value]);
            if (row == kPart) std::snprintf(text, sizeof text, "%s", kParts[value].name);
            if (row == kSpeed) std::snprintf(text, sizeof text, "%s", kSpeeds[value]);
            if (row == kRoll) std::snprintf(text, sizeof text, "%d degrees", int(std::lround(now_.roll * 180 / kPi)));
            if (row == kEffects) std::snprintf(text, sizeof text, "%s", value ? "Hidden" : "Shown");
            if (row == kDepth) std::snprintf(text, sizeof text, "%s", value ? "On" : "Off");
            if (row == kFocus) std::snprintf(text, sizeof text, "%.1f m", focus_);
            if (row == kTint) std::snprintf(text, sizeof text, "%s", kTints[value].name);
            if (row == kShadows && value < 0) std::snprintf(text, sizeof text, "Default");
            if (row == kFace) std::snprintf(text, sizeof text, "Player %d", value + 1);
            if (row >= kExpression && value < 0) std::snprintf(text, sizeof text, "Default");
            if (row == kSun) std::snprintf(text, sizeof text, "%d degrees", value * 15);
            menu.rows.emplace_back(kRanges[row].name, text);
        }
        ShowPhotoMenu(std::move(menu));
    }
} photo;

extern Hook frame_start;
void FrameStart(PPCContext& __restrict ctx, uint8_t* base) {
    const uint32_t program = ctx.r3.u32;
    frame_start.game(ctx, base);
    PreparePlanetDestruction(base);
    photo.tick(ctx, Memory{base}, program);
}
Hook frame_start{0x823A4BA0, FrameStart};

// The parts of a frame in which everything moves: (world). The one that draws is not here.
template <Hook* hook>
void Part(PPCContext& __restrict ctx, uint8_t* base) {
    if (!photo.stops(ctx.r3.u32)) hook->game(ctx, base);
}
extern Hook part_1, part_2, part_3, part_5;
void LastPart(PPCContext& __restrict ctx, uint8_t* base) {
    Part<&part_3>(ctx, base);
    photo.write(Memory{base});  // a cut-in may have moved the camera in a single step
}
Hook part_1{0x823A6E80, Part<&part_1>}, part_2{0x823A6F28, Part<&part_2>}, part_3{0x823A6F70, LastPart}, part_5{0x823A7000, Part<&part_5>};

// Moves a model's face: (model)
extern Hook move_face;
void MoveFace(PPCContext& __restrict ctx, uint8_t* base) {
    const uint32_t at = ctx.r3.u32;
    move_face.game(ctx, base);
    photo.set_pupils(Memory{base}, at);
}
Hook move_face{0x8212A668, MoveFace};

extern Hook battle_camera;
void BattleCamera(PPCContext& __restrict ctx, uint8_t* base) {
    if (photo.active() || SpaceCamera(Memory{base})) return;
    const Duel duel(Memory{base}, CameraFighter(Memory{base}, ctx.r3.u32));
    battle_camera.game(ctx, base);
}
Hook battle_camera{0x821A1438, BattleCamera};

// Draws the health bars, and everything that belongs to them after it.
extern Hook draw_hud;
void DrawHud(PPCContext& __restrict ctx, uint8_t* base) {
    static uint32_t marked = 0;
    constexpr uint32_t kWithoutParts = 0x10000000;
    const Memory memory{base};
    const uint32_t hud = ctx.r3.u32, flags = memory.get(hud + 0x20);
    if (PhotoHidesHud()) {
        if (!(flags & kWithoutParts)) memory.set(hud + 0x20, flags | kWithoutParts), marked = hud;
        return;
    }
    if (std::exchange(marked, 0) == hud) memory.set(hud + 0x20, flags & ~kWithoutParts);
    draw_hud.game(ctx, base);
}
Hook draw_hud{0x822083F8, DrawHud};

// Gives a material its constants: (material, list). Each is a name, a kind (0 ends the list), a size and the value.
extern Hook set_material;
void SetMaterial(PPCContext& __restrict ctx, uint8_t* base) {
    if (!photo.active()) return set_material.game(ctx, base);
    const Memory memory{base};
    std::array<std::pair<uint32_t, uint32_t>, 32> old;
    size_t count = 0;
    for (uint32_t at = memory.get(ctx.r4.u32); at && memory.get16(at + 4) && count + 4 <= old.size(); at += 8 + memory.get16(at + 6)) {
        const uint32_t size = memory.get16(at + 6);
        std::array<uint32_t, 4> words{};
        const uint32_t used = std::min(size / 4, 4u);
        for (uint32_t i = 0; i < used; ++i) words[i] = memory.get(at + 8 + i * 4);
        photo.light(memory, memory.get(at), at + 8, size);
        for (uint32_t i = 0; i < used; ++i)
            if (memory.get(at + 8 + i * 4) != words[i]) old[count++] = {at + 8 + i * 4, words[i]};
    }
    set_material.game(ctx, base);
    while (count) --count, memory.set(old[count].first, old[count].second);
}
Hook set_material{0x823C3288, SetMaterial};

// Two kinds of flat effect pictures.
template <Hook* hook>
void DrawPictures(PPCContext& __restrict ctx, uint8_t* base) {
    if (!photo.hides_effects()) hook->game(ctx, base);
}
extern Hook draw_pictures, draw_more_pictures;
Hook draw_pictures{0x823B7DB0, DrawPictures<&draw_pictures>}, draw_more_pictures{0x823B8128, DrawPictures<&draw_more_pictures>};

Hook* const all[] = {&frame_start, &part_1, &part_2, &part_3, &part_5, &battle_camera, &draw_hud, &set_material, &draw_pictures, &draw_more_pictures, &set_expression, &move_models, &dress_models, &move_face};

}  // namespace

std::span<Hook* const> PhotoModeHooks() { return all; }
bool PhotoPad(uint32_t user, uint8_t* state, bool fight) { return photo.pad(user, state, fight); }
void PhotoSees(const Camera& camera) { photo.see(camera); }
bool PhotoHidesHud() { return photo.hides_hud() || SpaceFilmRuns(); }
bool PhotoHidesEffects() { return photo.hides_effects(); }
