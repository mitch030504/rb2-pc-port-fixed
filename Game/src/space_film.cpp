#include "space_film.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

#include <rex/logging/log_category.h>

#include "../../PortNative/features.h"
#include "mods.h"
#include "photo_mode.h"

namespace {

namespace mods = rb2::modloader;
constexpr float kPi = 3.14159265f;

Hook start_effect{0x82242548, nullptr};   // (bank, description, 0)
Hook signal_effect{0x82242460, nullptr};  // (effects, number, bit); bit 2 ends it
Hook take_object{0x823B85E0, nullptr}, make_file{0x823BE8A8, nullptr}, open_file{0x823BF058, nullptr};

Vec vec(const mods::SpacePath::Point& p) { return {p[0], p[1], p[2]}; }

// An effect whose files are the mod's: an entry like those that the game has for the effects of its own files.
class OwnEffect {
public:
    void load(const PPCContext& ctx, uint8_t* base, const mods::Features::SpaceEffect& from, const mods::Bytes& sprites, const mods::Bytes& pixels) {
        if (tried_) return;
        tried_ = true;
        constexpr uint32_t kParameters = 208, kEntry = 0x118, kFileObject = 244, kFlags = 136, kKeep = 1, kPixels = 228, kCount = 216;
        if (from.effect.size() < 0x80 || from.parameters.size() != kParameters || sprites.empty() || pixels.empty()) return;
        const Memory memory{base};
        auto* const heap = rex::kernel::ThreadState::Get()->GetAddressSpace();
        const auto put = [&](const mods::Bytes& bytes, bool physical) {
            const uint32_t at = physical ? heap->SystemHeapAlloc(uint32_t(bytes.size()), 4096, rex::kernel::kSystemHeapPhysical) : heap->SystemHeapAlloc(uint32_t(bytes.size()), 4096);
            if (at) std::ranges::copy(bytes, base + at);
            return at;
        };
        // Both kinds of scene have the same pictures.
        static const uint32_t textures = [&]() -> uint32_t {
            const uint32_t names = put(sprites, false), data = put(pixels, true), file = names && data ? call(take_object, ctx, base, {kFileObject}) : 0;
            if (!file) return 0;
            std::fill_n(base + file, kFileObject, uint8_t(0));
            call(make_file, ctx, base, {file, names, 0});
            memory.set(file + kPixels, data), memory.set(file + kFlags, memory.get(file + kFlags) | kKeep);
            call(open_file, ctx, base, {file});
            return memory.get(file + kCount) ? file : 0;
        }();
        const uint32_t effect = put(from.effect, false), parameters = put(from.parameters, false), entry = put(mods::Bytes(kEntry), false);
        if (!textures || !effect || !parameters || !entry) return;
        memory.set(entry + 8, effect), memory.set(entry + 12, textures), memory.set(entry + 24, parameters);
        effect_ = effect, size_ = uint32_t(from.effect.size()), parameters_ = parameters, entry_ = entry;
    }

    bool start(const PPCContext& ctx, uint8_t* base, const Vec& at, const Vec& direction, float size, uint32_t colour) {
        const Memory memory{base};
        const uint32_t known = memory.get(0x8264C36C);
        if (!entry_ || !known) return false;
        constexpr uint32_t kBank = 7;
        memory.set(parameters_ + 12, colour);
        PPCContext own = ctx;
        own.r1.u64 -= 512;
        const uint32_t room = own.r1.u32 + 256;
        std::fill_n(base + room, 0x60, uint8_t(0));
        for (uint32_t i = 8; i <= 20; i += 4) memory.set(room + i, ~0u);
        set_vec(memory, room + 0x20, at), set_float(memory, room + 0x2C, 1), set_vec(memory, room + 0x30, direction), set_float(memory, room + 0x3C, 1);
        set_float(memory, room + 0x44, size), memory.set(room + 0x50, 1);
        // The entry takes the place of the bank's first one, for this one call.
        const uint32_t place = memory.get(known + 4) + memory.get(known + 12 + kBank * 4) * 4, was = memory.get(place);
        memory.set(place, entry_);
        number_ = call(start_effect, own, base, {kBank, room, 0});
        memory.set(place, was);
        return running(memory);
    }
    bool running(const Memory& memory) const { return number_ < 128 && memory.get(at(memory) + 0x2C4) & 1 && memory.get(at(memory) + 16) == effect_; }
    void turn(const Memory& memory, const Vec& direction) const {
        if (running(memory)) set_vec(memory, at(memory) + 0x250, direction);
    }
    void end(const PPCContext& ctx, uint8_t* base) {
        if (running({base})) call(signal_effect, ctx, base, {Memory{base}.get(0x8264C37C), number_, 2});
        number_ = ~0u;
    }
    bool has(uint32_t record) const { return record - effect_ < size_; }

private:
    bool tried_ = false;
    uint32_t effect_ = 0, size_ = 0, parameters_ = 0, entry_ = 0, number_ = ~0u;
    uint32_t at(const Memory& memory) const { return memory.get(memory.get(0x8264C37C)) + number_ * 0x710; }
};

// The colours that the effects can have, by their hue in degrees.
uint32_t nearest_colour(const Vec& c) {
    constexpr std::pair<uint32_t, float> kColours[]{{0, 52}, {1, 0}, {3, 275}, {4, 200}, {5, 325}, {6, 180}, {7, 220}, {8, 115}, {9, 14}, {10, 30}};
    const float hue = std::atan2(std::sqrt(3.f) * (c.y - c.z), 2 * c.x - c.y - c.z) * 180 / kPi;
    return std::ranges::min_element(kColours, {}, [&](const auto& known) { return std::abs(std::remainder(known.second - hue, 360.f)); })->first;
}

struct Film {
    OwnEffect effects[2];  // one that explodes, a beam
    const mods::Features::Course* course = nullptr;
    SpaceShot shot{};
    bool on = false, own_beam = false;  // the attack keeps its own effect
    float particles = 0;                // how large the attack's own ones are; 0: not seen
    float yaw = 0, time = 0, size = 1;
    Vec anchor;
    std::optional<View> before;
    uint32_t fight = 0;

    Vec turned(const Vec& v) const { return {v.x * std::cos(yaw) + v.z * std::sin(yaw), v.y, v.z * std::cos(yaw) - v.x * std::sin(yaw)}; }
    Vec place(const Vec& p) const { return anchor + turned((p - vec(course->path->origin())) * size); }
    struct Pose {
        Vec eye, forward, up;
        float angle;
    };
    Pose pose(float tick) const {
        const auto from = course->path->at(tick);
        return {place(vec(from.eye)), turned(vec(from.forward)), turned(vec(from.up)), from.angle};
    }
    Vec direction() const { return normalized(turned(vec(course->path->direction(time)))); }
} film;

// The value for the attack of the film, if the list has it.
std::optional<float> value_in(const std::vector<mods::Features::Attack>& list) {
    const auto own = std::ranges::find_if(list, [](const auto& one) { return one.character == film.shot.character && one.attack == film.shot.attack; });
    return own == list.end() ? std::nullopt : std::optional(own->cut);
}

// Draws the stage: (stage, draw list). Now there is only black, far away: the game's effects are transparent where they are close to something solid.
extern Hook draw_stage;
void DrawStage(PPCContext& __restrict ctx, uint8_t* base) {
    if (!film.on) return draw_stage.game(ctx, base);
    constexpr float kFar = 600;
    const Camera camera(ctx, base);
    std::vector<Corner> corners;
    add_square(corners, camera.eye + camera.forward * kFar, normalized(camera.to_x) * kFar * 4, normalized(camera.to_y) * kFar * 4, color({0, 0, .015f}, 1));
    ::draw(ctx, base, ctx.r4.u32, 0, corners, {.solid = true, .over = true});
}
Hook draw_stage{0x82269490, DrawStage};

// The game's shade over the world while an attack is shown, before its effects: (effects, draw list, ...). Not over the planet.
extern Hook draw_shade;
void DrawShade(PPCContext& __restrict ctx, uint8_t* base) {
    if (!film.on) draw_shade.game(ctx, base);
}
Hook draw_shade{0x822446F0, DrawShade};

// The size of a particle has been worked out: (particle). The attack's own ones are larger in space.
extern Hook particle_size;
void ParticleSize(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t particle = ctx.r3.u32;
    particle_size.game(ctx, base);
    if (!film.on || !film.particles || film.effects[film.shot.beam].has(memory.get(particle + 4))) return;
    if (const uint32_t sprite = memory.get(particle + 0xBC))
        for (const uint32_t at : {sprite + 0x280, sprite + 0x284}) set_float(memory, at, get_float(memory, at) * film.particles);
}
Hook particle_size{0x823B2150, ParticleSize};

Hook* const all[] = {&start_effect, &signal_effect, &take_object, &make_file, &open_file, &particle_size, &draw_stage, &draw_shade};

}  // namespace

std::span<Hook* const> SpaceFilmHooks() { return all; }

bool StartSpaceFilm(const PPCContext& ctx, uint8_t* base, const SpaceShot& shot) {
    const Memory memory{base};
    const auto& set = GetFeatures();
    const auto& course = shot.beam ? set.beam : set.explosion;
    const uint32_t from = fighter(memory, shot.attacker), to = fighter(memory, 1 - shot.attacker);
    if (!course.path || !from || !to) return false;
    film.course = &course, film.shot = shot, film.time = 0, film.fight = battle(memory);
    film.size = course.scale > 0 ? course.scale : set.scale;
    film.own_beam = value_in(set.own_beams).has_value();
    film.particles = value_in(set.effect_sizes).value_or(film.own_beam ? course.effect_size : 0);
    film.anchor = get_vec(memory, to + 0x30) + Vec{0, set.anchor_height, 0};
    // The beam of the path goes the way that the attack goes. One that explodes is seen from that side.
    const Vec way = get_vec(memory, to + 0x30) - get_vec(memory, from + 0x30);
    const Vec of_path = shot.beam ? vec(course.path->direction(0)) : vec(course.path->at(0).eye);
    film.yaw = std::atan2(way.x, way.z) - std::atan2(of_path.x, of_path.z);
    if (!film.own_beam) {
        OwnEffect& effect = film.effects[shot.beam];
        effect.load(ctx, base, course.effect, set.effect_sprites, set.effect_pixels);
        const auto colour = value_in(set.effect_colours);
        if (!effect.start(ctx, base, film.anchor, film.direction(), shot.beam ? film.size : film.size * set.blast_size * .075f, colour ? uint32_t(*colour) : nearest_colour(shot.tint))) {
            static bool told = false;
            if (!std::exchange(told, true)) REXLOG_WARN("Planet Destruction: the effect of the mod does not start");
            return false;
        }
    }
    film.on = true;
    return true;
}

void TickSpaceFilm(const Memory& memory, int time) {
    if (!film.on) return;
    film.time = float(time);
    if (!film.own_beam) film.effects[film.shot.beam].turn(memory, film.direction());
}

void EndSpaceFilm(const PPCContext& ctx, uint8_t* base) {
    if (!std::exchange(film.on, false)) return;
    film.effects[film.shot.beam].end(ctx, base);
    if (film.before && film.fight == battle({base})) WriteView({base}, *film.before);
    film.before.reset();
}

bool SpaceFilmRuns() { return film.on; }

bool SpaceCamera(const Memory& memory) {
    if (!film.on) return false;
    if (!film.before) film.before = ReadView(memory);
    if (!film.before) return false;
    const auto pose = film.pose(film.time);
    // The roll is the angle between the way up in the picture and the one in the world.
    const Vec side = normalized(cross(pose.forward, {0, 1, 0})), straight = cross(side, pose.forward);
    WriteView(memory, {pose.eye, pose.eye + pose.forward * 100, std::atan2(dot(pose.up, side), dot(pose.up, straight)) * GetFeatures().roll_sign,
                       std::clamp(2 * std::atan(std::tan(pose.angle / 2) / film.before->aspect) * 180 / kPi, 1.f, 150.f), film.before->aspect});
    return true;
}

bool SpaceHides(uint32_t record) { return film.on && !film.particles && !film.effects[film.shot.beam].has(record); }

void DrawSpace(PPCContext& ctx, uint8_t* base, uint32_t list) {
    if (!film.on) return;
    const Camera camera(ctx, base);
    const auto& set = GetFeatures();
    const Vec right = normalized(camera.to_x), up = normalized(camera.to_y);
    const float tall = length(camera.to_w) / length(camera.to_y), wide = length(camera.to_w) / length(camera.to_x);
    std::vector<Corner> corners;
    const auto grey = [](float light) { return color(Vec{1, 1, 1} * std::min(light, 1.f), 1); };
    constexpr float kNear = 5;
    // The sky is a ball around the eye. Only the part that can be seen.
    constexpr int kAround = 48, kDown = 24;
    const auto on_ball = [&](int around, int down) {
        const float a = float(around) * 2 * kPi / kAround, b = float(down) * kPi / kDown;
        const Vec way{std::sin(a) * std::sin(b), std::cos(b), std::cos(a) * std::sin(b)};
        return Corner{camera.eye + way * kNear, grey(set.sky_brightness), a / (2 * kPi) * set.sky_tiles, b / (2 * kPi) * set.sky_tiles};
    };
    const float seen = std::cos(std::min(std::atan(std::hypot(tall, wide)) + .25f, 3.f));
    for (int around = 0; around < kAround; ++around)
        for (int down = 0; down < kDown; ++down) {
            const std::array quad{on_ball(around, down), on_ball(around + 1, down), on_ball(around + 1, down + 1), on_ball(around, down + 1)};
            if (std::ranges::any_of(quad, [&](const Corner& c) { return dot(normalized(c.at - camera.eye), camera.forward) > seen; })) corners.insert(corners.end(), quad.begin(), quad.end());
        }
    ::draw(ctx, base, list, film.shot.sky, corners, {.over = true, .glow = true}), corners.clear();

    // The planet stays where it is while the camera moves: beside the middle of the picture at one moment of the path.
    const auto& course = *film.course;
    const auto then = film.pose(course.reference_tick);
    const Vec side = normalized(cross(then.forward, then.up) * (dot(cross(camera.forward, up), right) < 0 ? -1.f : 1.f));
    constexpr float kDegree = kPi / 180;
    const Vec beside = side * set.right_sign * std::cos(course.planet_angle * kDegree) + then.up * std::sin(course.planet_angle * kDegree);
    Vec at = normalized(then.forward * std::cos(course.planet_offset * kDegree) + beside * std::sin(course.planet_offset * kDegree));
    float radius = std::tan(course.planet_radius * (film.shot.beam ? 12 : 20) * kDegree);
    if (!film.shot.beam) {  // here it is a ball beside the place that explodes
        const Vec to = film.place({.61f, -10, -63.1f}) - camera.eye;
        const float distance = length(to), ball = 30 * film.size * course.planet_radius;
        at = normalized(to), radius = distance > ball * 1.01f ? ball / std::sqrt(distance * distance - ball * ball) : 1;
    }
    const Vec across = normalized(cross(at, cross(side, at))), above = cross(across, at) * (dot(cross(across, at), then.up) < 0 ? -1.f : 1.f);
    constexpr int kSides = 64;
    const auto on = [&](int n, float distance) {
        const float angle = float(n) * 2 * kPi / kSides;
        return camera.eye + (at + (across * std::cos(angle) + above * std::sin(angle)) * (radius * distance)) * kNear;
    };
    const uint32_t light = grey(set.planet_brightness), haze = color({.612f, .713f, .85f}, .8f), none = color({.612f, .713f, .85f}, 0);
    for (int i = 0; i < kSides; i += 2) {
        corners.push_back({camera.eye + at * kNear, light, .5f, .5f});
        for (int k = 0; k < 3; ++k) {
            const float angle = float(i + k) * 2 * kPi / kSides;
            corners.push_back({on(i + k, 1), light, .5f + .5f * std::cos(angle), .5f - .5f * std::sin(angle)});
        }
    }
    ::draw(ctx, base, list, film.shot.planet, corners, {.over = true}), corners.clear();
    for (const auto& [from, to, inner, outer] : {std::tuple{.94f, 1.f, none, haze}, std::tuple{1.f, 1.12f, haze, none}})
        for (int i = 0; i < kSides; ++i) corners.insert(corners.end(), {{on(i, from), inner}, {on(i + 1, from), inner}, {on(i + 1, to), outer}, {on(i, to), outer}});
    ::draw(ctx, base, list, 0, corners, {.over = true});
}
