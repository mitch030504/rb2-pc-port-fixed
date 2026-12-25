#include "world_effects.h"

#include <array>
#include <optional>
#include <unordered_map>
#include <vector>

#include "auras.h"
#include "mods.h"
#include "moveset_events.h"
#include "pc_menu.h"
#include "photo_mode.h"
#include "planet_destruction.h"
#include "world_draw.h"
#include <rex/apu/audio_system.h>
#include <rex/logging/log_category.h>

namespace {

// The ground: a ray straight down through the stage, from half above the middle to half below it.
Hook ray_down{0x82192398, nullptr};
std::optional<Ground> find_ground(PPCContext& ctx, uint8_t* base, const Vec& middle, float half, float least_flat) {
    const Memory memory{base};
    PPCContext own = ctx;
    own.r1.u64 -= 512;  // room on the game's stack
    const uint32_t result = own.r1.u32 + 256, from = own.r1.u32 + 384;
    set_float(memory, from, middle.x), set_float(memory, from + 4, middle.y), set_float(memory, from + 8, middle.z), set_float(memory, from + 12, 1);
    own.r3.u64 = result, own.r4.u64 = from, own.f1.f64 = half;
    ray_down.game(own, base);
    const Vec point = get_vec(memory, result), normal = get_vec(memory, result + 32);
    const float size = length(normal);
    if (!own.r3.u32 || !(std::abs(point.y - middle.y) <= half) || !(size > .5f && size < 2) || normal.y / size < least_flat) return {};
    return Ground{point, normal * (1 / size)};
}

// The same, remembered for each half metre. A place gets no answer in this tick when there were too many new ones.
class GroundMap {
public:
    GroundMap(int rays, float half, float least_flat) : most_rays_(rays), half_(half), least_flat_(least_flat) {}
    void clear() { places_.clear(); }
    void next_tick() { rays_ = 0; }
    std::optional<Ground> at(PPCContext& ctx, uint8_t* base, float x, float z, float height) {
        const int32_t column = int32_t(std::floor(x * 2)), row = int32_t(std::floor(z * 2));
        const uint64_t key = uint64_t(uint32_t(column)) << 32 | uint32_t(row);
        auto place = places_.find(key);
        if (place == places_.end()) {
            if (rays_ >= most_rays_) return {};
            ++rays_;
            place = places_.emplace(key, find_ground(ctx, base, {(column + .5f) / 2, height, (row + .5f) / 2}, half_, least_flat_)).first;
        }
        if (!place->second) return {};
        Ground ground = *place->second;
        const Vec& n = ground.normal;
        ground.point = {x, ground.point.y - ((x - ground.point.x) * n.x + (z - ground.point.z) * n.z) / n.y, z};
        return ground;
    }

private:
    std::unordered_map<uint64_t, std::optional<Ground>> places_;
    int most_rays_, rays_ = 0;
    float half_, least_flat_;
};

// The sound of the rain, when a mod has one: a loop that goes on by itself beside the game's sound. Its queue holds about 40 ms and is filled in every tick.
// shortcut: it stops at once in the pause menu, where no ticks come; the original fades it out in 0.3 s.
void play_rain(float volume) {
    const auto& sound = GetFeatures().sound;
    static std::optional<rex::apu::AudioStreamID> stream;
    static size_t at;
    static float loud;
    auto* const audio = sound.empty() || (volume <= 0 && loud == 0) || loud < 0 ? nullptr : REX_AUDIO();
    if (!audio) return;
    if (!stream) {
        auto opened = audio->OpenStream([] {});
        if (!opened) {
            REXLOG_WARN("the sound of the rain has no place in the sound system");
            loud = -1;
            return;
        }
        stream = *opened;
    }
    constexpr size_t kSamples = rex::apu::kAudioChannelSamples;
    for (std::array<float, rex::apu::kAudioFrameSamples> frame{};;) {  // the channels one after another, left and right first
        const size_t before = at;
        const float was = loud;
        for (size_t i = 0; i < kSamples; ++i, at = (at + 1) % sound.size()) {
            loud += std::clamp(volume - loud, -1 / 14400.f, 1 / 14400.f);  // all of it in 0.3 s
            frame[i] = sound[at][0] * loud, frame[kSamples + i] = sound[at][1] * loud;
        }
        if (audio->Submit(*stream, frame)) continue;
        at = before, loud = was;  // the queue is full
        return;
    }
}

// Raging Rain: it rains while a fighter is in Raging Soul. The numbers are the original port's, or a mod's.
class Rain {
public:
    void tick(PPCContext& ctx, uint8_t* base, bool raging, const Vec& eye, const Vec& forward) {
        const Memory memory{base};
        const auto& look = GetFeatures();
        if (const uint32_t now = battle(memory); now != battle_) *this = {}, battle_ = now;
        if (!RagingRain()) raging = false, strength_ = 0;
        strength_ = clamp01(strength_ + (raging ? kTick / std::max(kTick, look.rise_seconds) : -kTick / std::max(kTick, look.fall_seconds)));
        play_rain(strength_ * look.volume);
        if (strength_ == 0) return splashes_.clear(), ground_.clear(), void(clock_ = 0);
        clock_ += kTick;
        sea_age_ += kTick;
        ground_.next_tick();
        for (auto& splash : splashes_) splash.age += kTick / kSplashSeconds;
        std::erase_if(splashes_, [](const Splash& splash) { return splash.age >= 1; });
        for (int wanted = int(random01() + 12.8f * strength_ * look.splashes / kSplashSeconds); wanted > 0 && splashes_.size() < 768; --wanted) {
            const uint32_t near_player = random01() < .6f ? 0 : uint32_t(random01() * 3);
            const uint32_t at = near_player ? fighter(memory, near_player - 1) : 0;
            const Vec middle = at ? get_vec(memory, at + 0x30) : eye + Vec{forward.x, 0, forward.z} * 10;
            const float angle = random01() * 6.2831853f, distance = (at ? 7 : 13) * std::sqrt(random01());
            auto ground = ground_.at(ctx, base, middle.x + std::cos(angle) * distance, middle.z + std::sin(angle) * distance, 60);
            if (!ground) continue;
            if (sea_age_ < .5 && ground->point.y < sea_) ground->point.y = sea_, ground->normal = {0, 1, 0};
            splashes_.push_back({*ground, look.splash_size * (.7f + .7f * random01()), 0, random01()});
        }
    }

    void draw(PPCContext& ctx, uint8_t* base, uint32_t list, const Camera& camera) {
        if (strength_ == 0 || battle(Memory{base}) != battle_) return;
        const bool sea = sea_age_ < .5;
        if (sea && camera.eye.y < sea_) return;
        corners_.clear();
        const auto& look = GetFeatures();
        const Vec speed{look.wind[0], -look.speed, look.wind[1]}, fall = normalized(speed), light = Vec{look.color[0], look.color[1], look.color[2]} * look.brightness;
        float before = 1.3f;  // the box of the layer before
        for (size_t i = 0; const auto& layer : kLayers) {
            const Vec corner = camera.eye + camera.forward * (.35f * layer.box) - Vec{.5f, .5f, .5f} * layer.box;
            for (const size_t last = i + layer.drops; i < last; ++i) {
                const Drop& drop = drops()[i];
                const float seen = clamp01((strength_ * look.density - .85f * drop.order) / .15f);
                if (seen == 0) continue;
                const float moved = float(std::fmod(clock_ * drop.speed, double(layer.box)));
                const auto place = [&](float at, float along_axis, float from) {
                    const float along = at * layer.box + along_axis * moved - from;
                    return along - layer.box * std::floor(along / layer.box);
                };
                const Vec in{place(drop.at.x, speed.x, corner.x), place(drop.at.y, speed.y, corner.y), place(drop.at.z, speed.z, corner.z)};
                const Vec head = corner + in, tail = head - fall * (layer.length * drop.length);
                if (!camera.sees(head, layer.length) || (sea && head.y < sea_)) continue;
                const Vec to_eye = camera.eye - head;
                const float distance = length(to_eye), pixel = camera.pixel * std::max(camera.depth(head), .1f);
                const float edge = std::min({in.x, in.y, in.z, layer.box - in.x, layer.box - in.y, layer.box - in.z}) / (.12f * layer.box);
                const float width = std::clamp(layer.width, 1.1f * pixel, 3.5f * pixel);
                const float alpha = look.color[3] * seen * clamp01(edge) * clamp01(distance / (.3f * before) - .5f) * std::min(1.f, layer.width / width);
                if (alpha < .01f) continue;
                const Vec side = normalized(cross(fall, to_eye)) * (width / 2);
                const uint32_t bright = color(light, alpha), clear = color(light, 0);
                corners_.insert(corners_.end(), {{tail - side, clear}, {tail + side, clear}, {head + side, bright}, {head - side, bright}});
            }
            before = layer.box;
        }
        ::draw(ctx, base, list, 0, corners_);
        draw_splashes(ctx, base, list, camera);
    }

    void see_sea(float height) { sea_ = height, sea_age_ = 0; }

private:
    static constexpr float kTick = 1 / 60.f, kSplashSeconds = .28f;
    struct Layer {
        float box;
        size_t drops;
        float width, length;
    };
    static constexpr Layer kLayers[] = {{12, 2600, .011f, .55f}, {36, 9000, .022f, 1}, {110, 9000, .05f, 2.2f}};
    struct Drop {
        Vec at;               // in its box, 0 to 1
        float order;          // the more it rains, the more of them are seen
        float speed, length;  // of the usual one
    };
    struct Splash {
        Ground ground;
        float size, age, seed;
    };

    uint32_t battle_ = 0;
    float strength_ = 0, sea_ = 0;
    double clock_ = 0, sea_age_ = 1;
    std::vector<Splash> splashes_;
    GroundMap ground_{32, 110, .45f};
    std::vector<Corner> corners_;

    static const std::vector<Drop>& drops() {
        static const auto all = [] {
            std::vector<Drop> made;
            for (const auto& layer : kLayers)
                for (size_t i = 0; i < layer.drops; ++i) made.push_back({{random01(), random01(), random01()}, random01(), std::array{.86f, .95f, 1.04f, 1.15f}[i % 4], .7f + .6f * random01()});
            return made;
        }();
        return all;
    }

    // A ring that grows on the ground, and six droplets that jump up.
    void draw_splashes(PPCContext& ctx, uint8_t* base, uint32_t list, const Camera& camera) {
        static const uint32_t ring = make_texture(base, [](float x, float y) { return color({1, 1, 1}, 1 - std::abs(std::hypot(x, y) - .8f) / .16f); });
        const auto& [red, green, blue, solid] = GetFeatures().splash_color;
        const Vec tone{red, green, blue};
        std::vector<Corner> rings;
        corners_.clear();
        const Vec right = normalized(cross(camera.forward, {0, 1, 0})), up = cross(right, camera.forward);
        for (const auto& [ground, size, age, seed] : splashes_) {
            const Vec to_eye = camera.eye - ground.point;
            const float distance = length(to_eye), pixel = camera.pixel * std::max(camera.depth(ground.point), .1f);
            const float seen = clamp01((distance - .6f) / .4f) * clamp01(size / pixel - 1);
            if (seen == 0 || !camera.sees(ground.point, size)) continue;
            const Vec middle = ground.point + normalized(to_eye) * std::min(.02f * distance, .06f);
            const float radius = 1.3f * size * (.15f + .8f * std::sqrt(age)) / .8f;
            const Vec one = normalized(cross(ground.normal, {0, 0, 1})) * radius, other = normalized(cross(one, ground.normal)) * radius;
            const uint32_t faint = color(tone, 1.09f * solid * (1 - age) * seen);
            rings.insert(rings.end(), {{middle - one - other, faint, 0, 0}, {middle + one - other, faint, 1, 0}, {middle + one + other, faint, 1, 1}, {middle - one + other, faint, 0, 1}});
            for (int i = 0; i < 6; ++i) {
                const float number = seed * 97 + float(i) * .618034f, r = number - std::floor(number), angle = float(i) * 1.0471976f + seed * 6;
                const float height = 1.15f * size * ((1.9f + 1.5f * r) * age - 3.2f * age * age), half = std::max(.06f * size, .6f * pixel);
                if (height < 0) continue;
                const Vec at = middle + Vec{std::cos(angle), 0, std::sin(angle)} * (.9f * size * age * (.5f + r)) + Vec{0, height, 0};
                const Vec across = right * half, along = up * half;
                const uint32_t tint = color(tone, solid * (1 - age * age) * seen);
                corners_.insert(corners_.end(), {{at - across - along, tint}, {at + across - along, tint}, {at + across + along, tint}, {at - across + along, tint}});
            }
        }
        if (ring) ::draw(ctx, base, list, ring, rings);
        ::draw(ctx, base, list, 0, corners_);
    }
};
Rain rain;

// Rising Rocks: stones and dust rise round a fighter who charges ki. The numbers are the original port's.
// shortcut: the colour of the ground is measured once per stage, the original takes it from the picture below the fighter; read that back when a stage
// with several colours bothers.
Vec ground_colour(uint8_t* base) {
    static constexpr Vec kGround[] = {{.18f, .28f, .10f}, {.44f, .27f, .12f}, {.51f, .39f, .28f}, {.09f, .13f, .12f}, {.49f, .49f, .47f}, {.55f, .59f, .27f}, {.23f, .24f, .13f},
                                      {.24f, .57f, .13f}, {.09f, .29f, .10f}, {.40f, .35f, .26f}, {.68f, .70f, .70f}, {.64f, .76f, .81f}, {.10f, .08f, .08f}, {.17f, .18f, .18f}};
    const Memory memory{base};
    const uint32_t chosen = memory.get(0x8264C3A4), stage = chosen ? memory.get(chosen + 0x34) : ~0u;
    return stage < std::size(kGround) && !CurrentStage(base) ? kGround[stage] : Vec{.45f, .36f, .26f};
}
// Stones between grass are brown.
Vec stone_colour(const Vec& ground) {
    const float bright = .3f * ground.x + .59f * ground.y + .11f * ground.z, grass = .12f + .78f * clamp01(4 * (ground.y - std::max(ground.x, ground.z)) / ground.y);
    return ground * (1 - grass) + Vec{1.28f, .95f, .66f} * (bright * grass);
}
Hook hear_place{0x82189E50, nullptr};
class Rocks {
public:
    explicit Rocks(uint32_t player) : player_(player) {}

    void tick(PPCContext& ctx, uint8_t* base, const Vec& eye, const Vec& forward) {
        const Memory memory{base};
        const uint32_t now = battle(memory), at = fighter(memory, player_);
        if (now != battle_ || !at || !RisingRocks()) return void((*this = Rocks(player_), battle_ = now));
        middle_ = get_vec(memory, at + 0x30);
        const bool raging = memory.get(at + 0x1450) == 2, burst = raging && !raging_;
        raging_ = raging;
        ground_.next_tick();
        const auto below = find_ground(ctx, base, middle_ - Vec{0, .85f, 0}, 1.65f, .55f);
        const bool charging = memory.get(at + 0xB90) == 0x37 && below;
        if (charging && !charging_) ground_.clear(), time_ = power_ = rocks_owed_ = dust_owed_ = 0, landed_ = false;
        if (!charging && charging_) stopped_with_ = std::min(1.f, float(rocks_.size()) / 130), power_ = 0;
        charging_ = charging;
        glow_ = clamp01(glow_ + (charging ? 1 / 24.f : -1 / 18.f));
        if (charging) {
            time_ += kTick;
            power_ = clamp01(power_ + (memory.get(at + 0x9BC) >= 2 ? 1 / 30.f : kTick / 2.8f));
            for (rocks_owed_ += (24 + 56 * power_) * std::min(1.f, time_ / .3f) * kTick; rocks_owed_ >= 1; --rocks_owed_) add_rock(ctx, base, below->point.y);
            for (dust_owed_ += (14 + 30 * power_) * kTick; dust_owed_ >= 1; --dust_owed_) add_dust(ctx, base, below->point.y);
        }
        for (auto& rock : rocks_) {
            if (burst && rock.state <= State::kFloats) {
                const Vec out = normalized(Vec{rock.at.x - middle_.x, 0, rock.at.z - middle_.z});
                rock.speed = out * (3 + 4 * random01()) + Vec{0, 1 + 2.5f * random01(), 0};
                rock.spin *= 4;
                rock.go(State::kFalls);
            }
            if (const auto place = ground_.at(ctx, base, rock.at.x, rock.at.z, rock.ground)) rock.ground = place->point.y;
            if (move(rock) && !landed_) landed_ = true, land(ctx, base, rock.at, eye, forward);
        }
        std::erase_if(rocks_, [](const Rock& rock) { return rock.alpha <= 0; });
        for (auto& puff : dust_) {
            puff.age += kTick;
            puff.at = puff.at + puff.speed * kTick;
            puff.speed.x *= .985f, puff.speed.z *= .985f;
        }
        std::erase_if(dust_, [](const Puff& puff) { return puff.age >= puff.life; });
    }

    // How dark the world is, from 0 to 1: the game dims it in Raging Soul, but not what is drawn here.
    void draw(PPCContext& ctx, uint8_t* base, uint32_t list, const Camera& camera, float dark) {
        const Memory memory{base};
        if ((rocks_.empty() && dust_.empty()) || battle(memory) != battle_) return;
        static const uint32_t stone = make_texture(base, [](float x, float y) {
            const float grain = .5f * noise(x * 7 + 9, y * 7 + 9) + .3f * noise(x * 17 + 40, y * 17 + 40) + .2f * noise(x * 31 + 80, y * 31 + 80);
            const float crack = 1 - clamp01(std::abs(noise(x * 3 + 20, y * 3 + 60) - .5f) / .05f);
            const float bright = (.55f + .45f * grain) * (1 - .4f * crack);
            return color({bright, bright, bright}, 1);
        });
        static const uint32_t cloud = make_texture(base, [](float x, float y) {
            const float inside = std::max(0.f, 1 - x * x - y * y);
            const float n = .55f * noise(x * 1.6f + 9, y * 1.6f + 9) + .3f * noise(x * 3.7f + 40, y * 3.7f + 40) + .15f * noise(x * 8.1f + 80, y * 8.1f + 80);
            return color({1, 1, 1}, smooth((n + .25f * inside - .34f) / .46f) * inside * inside);
        });
        static const uint32_t shade = make_texture(base, [](float x, float y) { return color({1, 1, 1}, std::pow(std::max(0.f, 1 - x * x - y * y), 2.f)); });
        if (!stone || !cloud || !shade) return;

        const float light = 1 - .55f * dark;
        const Vec earth = ground_colour(base), rubble = stone_colour(earth);
        const uint32_t lights = memory.get(memory.get(battle_ + 0x38) + 4);
        Vec sun = lights ? get_vec(memory, lights + 0x1770) * -1 : Vec{};
        sun = length(sun) > .1f && sun.y > .05f * length(sun) ? normalized(sun) : normalized({.35f, .85f, .39f});
        const Vec heart = middle_ + Vec{0, 1, 0};
        std::vector<Corner> stones, shadows, clouds;
        for (const auto& rock : rocks_) {
            if (!camera.sees(rock.at, rock.size * 2)) continue;
            const float size = rock.size * rock.alpha * smooth((length(camera.eye - rock.at) - .7f) / 1.3f), height = rock.at.y - rock.ground;
            if (size < .4f * camera.pixel * camera.depth(rock.at)) continue;
            const float dim = .5f * (1 - height / 2.2f) * rock.alpha;
            if (rock.size > .04f && height > 0 && dim > .02f) add_flat(shadows, camera, {rock.at.x, rock.ground, rock.at.z}, (1.5f + .5f * height) * rock.size, color(earth * (.25f * light), dim));
            // Turned round its axis.
            const float c = std::cos(rock.angle), sn = std::sin(rock.angle);
            const auto turn = [&](const Vec& p) { return p * c + cross(rock.axis, p) * sn + rock.axis * (dot(rock.axis, p) * (1 - c)); };
            std::array<Vec, 42> corners;
            for (size_t i = 0; i < rock.shape.size(); ++i) corners[i] = turn(rock.shape[i]);
            for (const auto& face : ball(rock.small).faces) {
                const Vec a = corners[face[0]], b = corners[face[1]], d = corners[face[2]], center = (a + b + d) * (1 / 3.f);
                Vec normal = normalized(cross(b - a, d - a));
                if (dot(normal, center) < 0) normal = normal * -1;
                const Vec at = rock.at + center * size, to_heart = heart - at;
                const float bright = (.30f + .28f * (.5f * normal.y + .5f) + .75f * clamp01(dot(normal, sun))) / (.58f + .75f * clamp01(sun.y)) * (.85f + .3f * rock.seed) * light * 1.25f;
                const float warm = 2 * clamp01(.25f + .75f * dot(normal, normalized(to_heart))) / (1 + .3f * dot(to_heart, to_heart)) * glow_ * .35f;
                const Vec tint{rubble.x * bright + (rubble.x + .12f) * warm, rubble.y * bright + (rubble.y + .12f) * .95f * warm, rubble.z * bright + (rubble.z + .12f) * .82f * warm};
                // The grain is laid on from the side the face looks to most.
                const Vec own = normalized(cross(rock.shape[face[1]] - rock.shape[face[0]], rock.shape[face[2]] - rock.shape[face[0]]));
                const int side = std::abs(own.x) > std::abs(own.y) && std::abs(own.x) > std::abs(own.z) ? 0 : std::abs(own.y) > std::abs(own.z) ? 1 : 2;
                for (const uint8_t i : face) {
                    const Vec& p = rock.shape[i];
                    stones.push_back({rock.at + corners[i] * size, color(tint, 1), .5f + .34f * (side == 0 ? p.y : p.x), .5f + .34f * (side == 2 ? p.y : p.z)});
                }
            }
        }
        const Vec right = normalized(cross(camera.forward, {0, 1, 0})), up = cross(right, camera.forward);
        for (const auto& puff : dust_) {
            const float size = puff.size * (1 + .9f * puff.age), t = puff.age / puff.life;
            const float alpha = 1.8f * std::min(1.f, 6 * t) * puff.strength * (1 - t) * clamp01((length(camera.eye - puff.at) - .5f) / 2);
            if (alpha < .01f || !camera.sees(puff.at, size)) continue;
            const Vec one = (right * std::cos(puff.seed) + up * std::sin(puff.seed)) * size, other = (up * std::cos(puff.seed) - right * std::sin(puff.seed)) * size;
            add_square(clouds, puff.at, one, other, color((earth * 1.2f + Vec{.04f, .04f, .04f}) * light, alpha));
        }
        ::draw(ctx, base, list, stone, stones, {.shape = Shape::kTriangles, .solid = true});
        ::draw(ctx, base, list, shade, shadows);
        ::draw(ctx, base, list, cloud, clouds);
    }

private:
    static constexpr float kTick = 1 / 60.f, kSize = .9f;
    enum class State { kComesOut, kFloats, kFalls, kLies, kFades };
    struct Rock {
        Vec at, speed, axis;
        float size, angle, spin, seed, ground;
        float comes_out, goal, rise, delay;  // seconds, metres, metres a second, seconds
        bool small;
        std::vector<Vec> shape;
        State state = State::kComesOut;
        float age = 0, wait = 0, turn = 0, alpha = 1;  // the age is that of the state
        void go(State next, float seconds = 0) { state = next, age = 0, wait = seconds; }
    };
    struct Puff {
        Vec at, speed;
        float size, strength, life, seed, age = 0;
    };
    struct Ball {
        std::vector<Vec> corners;
        std::vector<std::array<uint8_t, 3>> faces;
    };

    uint32_t player_, battle_ = 0;
    Vec middle_;
    bool charging_ = false, raging_ = false, landed_ = false;
    float time_ = 0, power_ = 0, glow_ = 0, rocks_owed_ = 0, dust_owed_ = 0, stopped_with_ = 0;
    std::vector<Rock> rocks_;
    std::vector<Puff> dust_;
    GroundMap ground_{12, 1.6f, .55f};

    // A ball of 20 triangles, or of 80 for the large stones.
    static const Ball& ball(bool small) {
        static const auto made = [] {
            const float g = 1.618034f;
            Ball coarse{{{-1, g, 0}, {1, g, 0}, {-1, -g, 0}, {1, -g, 0}, {0, -1, g}, {0, 1, g}, {0, -1, -g}, {0, 1, -g}, {g, 0, -1}, {g, 0, 1}, {-g, 0, -1}, {-g, 0, 1}},
                        {{0, 11, 5}, {0, 5, 1}, {0, 1, 7}, {0, 7, 10}, {0, 10, 11}, {1, 5, 9}, {5, 11, 4}, {11, 10, 2}, {10, 7, 6}, {7, 1, 8}, {3, 9, 4}, {3, 4, 2}, {3, 2, 6}, {3, 6, 8}, {3, 8, 9}, {4, 9, 5}, {2, 4, 11}, {6, 2, 10}, {8, 6, 7}, {9, 8, 1}}};
            for (auto& corner : coarse.corners) corner = normalized(corner);
            Ball fine{coarse.corners, {}};
            const auto between = [&](uint8_t a, uint8_t b) {
                const Vec middle = normalized(fine.corners[a] + fine.corners[b]);
                for (size_t i = 0; i < fine.corners.size(); ++i)
                    if (length(fine.corners[i] - middle) < .01f) return uint8_t(i);
                fine.corners.push_back(middle);
                return uint8_t(fine.corners.size() - 1);
            };
            for (const auto& [a, b, c] : coarse.faces) {
                const uint8_t ab = between(a, b), bc = between(b, c), ca = between(c, a);
                fine.faces.insert(fine.faces.end(), {{a, ab, ca}, {b, bc, ab}, {c, ca, bc}, {ab, bc, ca}});
            }
            return std::array{fine, coarse};
        }();
        return made[small];
    }

    static Vec random_direction() {
        const float y = random01() * 2 - 1, angle = random01() * 6.2831853f, r = std::sqrt(1 - y * y);
        return {std::cos(angle) * r, y, std::sin(angle) * r};
    }

    // The ball cut flat by 12 random planes and stretched.
    static std::vector<Vec> random_shape(bool small) {
        std::array<std::pair<Vec, float>, 12> planes;
        for (auto& [direction, distance] : planes) direction = random_direction(), distance = .6f + .35f * random01();
        const Vec stretch{.72f + .48f * random01(), .72f + .48f * random01(), .72f + .48f * random01()};
        auto shape = ball(small).corners;
        for (auto& corner : shape) {
            float reach = 1.2f;
            for (const auto& [direction, distance] : planes)
                if (const float toward = dot(direction, corner); toward > .01f) reach = std::min(reach, distance / toward);
            corner = {corner.x * reach * stretch.x, corner.y * reach * stretch.y, corner.z * reach * stretch.z};
        }
        return shape;
    }

    void add_puff(const Vec& at, const Vec& speed, float size, float strength, float life) {
        if (dust_.size() < 240) dust_.push_back({at, speed, size, strength, life, random01() * 6.2831853f});
    }

    void add_rock(PPCContext& ctx, uint8_t* base, float height) {
        if (rocks_.size() >= 180) return;
        const float widest = 2.2f + 2.6f * power_, distance = std::sqrt(1 + random01() * (widest * widest - 1)), angle = random01() * 6.2831853f;
        const auto place = ground_.at(ctx, base, middle_.x + std::cos(angle) * distance, middle_.z + std::sin(angle) * distance, height);
        if (!place) return;
        const float r = random01();
        float size = .022f + .05f * r * r;
        if (random01() < .05f + .13f * power_) size = .08f + random01() * (distance > 1.5f ? .05f + .1f * power_ : .05f);
        const bool small = size < .11f;
        size *= kSize;
        Rock rock{place->point - Vec{0, size, 0}, {}, random_direction(), size, random01() * 6.2831853f, 0, random01(), place->point.y, 0, 0, 0, .16f * random01(), small, random_shape(small)};
        rock.spin = (random01() < .5f ? -1 : 1) * (.4f + 2.2f * random01()) * (small ? 1 : .35f);
        rock.comes_out = small ? .12f + .28f * random01() : .45f + .35f * random01();
        rock.goal = small ? 1.4f + random01() * (1.2f + 2.4f * power_) : .5f + random01() * (.5f + 1.1f * power_);
        rock.rise = (.65f + .85f * power_) * (small ? .55f + .95f * random01() : .5f + .4f * random01());
        if (!small || random01() < .25f) add_puff(place->point, {0, .25f, 0}, 1.8f * size + .12f, .3f, .5f + .4f * random01());
        rocks_.push_back(std::move(rock));
    }

    void add_dust(PPCContext& ctx, uint8_t* base, float height) {
        const float angle = random01() * 6.2831853f, distance = .7f + random01() * (1.1f + 2.4f * power_);
        const Vec out{std::cos(angle), 0, std::sin(angle)};
        const auto place = ground_.at(ctx, base, middle_.x + out.x * distance, middle_.z + out.z * distance, height);
        if (place) add_puff(place->point + Vec{0, .1f, 0}, out * (.2f + .5f * random01()) + Vec{0, .12f + .33f * random01(), 0}, .35f + random01() * (.25f + .5f * power_), .13f + .11f * power_, 1 + .9f * random01());
    }

    // True when it hits the ground hard.
    bool move(Rock& rock) {
        rock.age += kTick;
        rock.angle += rock.spin * kTick * (rock.state == State::kFalls ? 1.6f : rock.state >= State::kLies ? 0 : 1);
        switch (rock.state) {
        case State::kComesOut: {
            const float k = std::min(1.f, rock.age / rock.comes_out), shake = .12f * rock.size;
            rock.at.y = rock.ground - rock.size + 1.45f * rock.size * k * k + shake * (random01() - .5f);
            if (k == 1) rock.go(State::kFloats);
            break;
        }
        case State::kFloats: {
            const float height = rock.at.y - rock.ground;
            const float wanted = rock.small ? rock.rise : std::min(rock.rise, std::max(-.5f, 1.4f * (rock.goal - height))) + .1f * std::sin(1.7f * rock.age + 6.2831853f * rock.seed);
            rock.speed.y += std::clamp(wanted - rock.speed.y, -3.5f * kTick, 3.5f * kTick);
            rock.turn += (.1f + .12f * rock.seed - rock.turn) * 2 * kTick;
            const float c = std::cos(rock.turn * kTick), sn = std::sin(rock.turn * kTick), x = rock.at.x - middle_.x, z = rock.at.z - middle_.z;
            rock.at = {middle_.x + x * c - z * sn, rock.at.y + rock.speed.y * kTick, middle_.z + x * sn + z * c};
            if (!charging_ && (rock.delay -= kTick) <= 0) rock.go(State::kFalls);
            else if (rock.small && height > rock.goal) rock.go(State::kFades, .25f + .35f * random01());
            break;
        }
        case State::kFalls: {
            if (rock.age > 4) return rock.alpha = 0, false;
            rock.speed.y -= 13 * kTick;
            rock.at = rock.at + rock.speed * kTick;
            if (rock.at.y > rock.ground + .45f * rock.size || rock.speed.y > 0) break;
            rock.at.y = rock.ground + .45f * rock.size;
            const float hit = -rock.speed.y;
            if (hit > 2 && rock.size >= .088f * kSize) add_puff({rock.at.x, rock.ground, rock.at.z}, {0, .3f, 0}, rock.size + .15f, .28f, .4f + .4f * random01());
            if (hit > 1.1f) {
                rock.speed = {rock.speed.x * .55f + .6f * (random01() - .5f), hit * (.18f + .16f * random01()), rock.speed.z * .55f + .6f * (random01() - .5f)};
                rock.spin *= .6f;
            } else {
                rock.go(State::kLies, .5f + .9f * random01());
            }
            return hit > 2;
        }
        case State::kLies:
            if (rock.age >= rock.wait) rock.go(State::kFades, .5f);
            break;
        case State::kFades: {
            const float k = std::min(1.f, rock.age / rock.wait);
            if (rock.small && rock.at.y > rock.ground + rock.size) rock.at.y += rock.speed.y * kTick;
            rock.alpha = 1 - k * k;
            break;
        }
        }
        return false;
    }

    // The game's own sound of falling stones.
    void land(PPCContext& ctx, uint8_t* base, const Vec& at, const Vec& eye, const Vec& forward) {
        const Memory memory{base};
        const uint32_t manager = memory.get(memory.get(0x8264C318) + 4);
        if (!manager) return;
        PPCContext own = ctx;
        own.r1.u64 -= 512;
        const uint32_t room = own.r1.u32 + 256;
        for (uint32_t i = 0; const Vec& v : {at, eye, forward}) set_float(memory, room + i, v.x), set_float(memory, room + i + 4, v.y), set_float(memory, room + i + 8, v.z), set_float(memory, room + i + 12, 1), i += 16;
        call(hear_place, own, base, {manager, room, room + 16, room + 32, room + 48, 0});
        const float distance = length(eye - at), volume = (.35f + .65f * stopped_with_) * get_float(memory, room + 48) / (1 + distance * distance / 324);
        if (!(volume > .01f)) return;
        own.r3.u64 = manager, own.r4.u64 = 1, own.r5.u64 = stopped_with_ > .3f ? 0x4A : 0x9D, own.r9.u64 = own.r10.u64 = 0;
        own.f1.f64 = std::min(1.f, volume), own.f2.f64 = get_float(memory, room + 52), own.f3.f64 = get_float(memory, room + 56);
        play_effect.game(own, base);
    }

    // On the ground, a little nearer to the eye than it.
    static void add_flat(std::vector<Corner>& corners, const Camera& camera, const Vec& at, float size, uint32_t tint) {
        const Vec to_eye = camera.eye - at;
        add_square(corners, at + normalized(to_eye) * std::min(.012f * length(to_eye), .05f), {size, 0, 0}, {0, 0, size}, tint);
    }
};
std::array rocks{Rocks(0), Rocks(1)};

// What both effects need to know of the first view.
struct View {
    Vec eye, forward;
    float dark = 0;  // 1 in the dark of Raging Soul
} first_view;

// Once per view and tick of a fight, not during a pause.
extern Hook view_tick;
void ViewTick(PPCContext& __restrict ctx, uint8_t* base) {
    const uint32_t view = ctx.r3.u32;
    const bool first = Memory{base}.get(view) == 0;
    view_tick.game(ctx, base);
    MovesetEvents(ctx, base, view);
    if (!first) return;
    const Memory memory{base};
    TickPlanetDestruction(ctx, base);
    bool raging = false;
    for (uint32_t player = 0; player < 2; ++player)
        if (const uint32_t at = fighter(memory, player)) raging |= memory.get(at + 0x1450) == 2;
    first_view.dark = clamp01(first_view.dark + (raging ? 1 : -1) / 30.f);
    rain.tick(ctx, base, raging, first_view.eye, first_view.forward);
    for (auto& of_player : rocks) of_player.tick(ctx, base, first_view.eye, first_view.forward);
    if (!GetAuras().empty())
        for (uint32_t player = 0; player < 2; ++player) {
            const uint32_t at = fighter(memory, player);
            const auto below = at ? find_ground(ctx, base, get_vec(memory, at + 0x30) - Vec{0, .85f, 0}, 1.65f, .55f) : std::nullopt;
            AuraTick(ctx, base, player, below);
        }
}
Hook view_tick{0x8219B6C0, ViewTick};

// Queues the effects of one view: (effects, view, draw list). The world is in the list before this, the health bars come after it.
extern Hook draw_effects;
void DrawEffects(PPCContext& __restrict ctx, uint8_t* base) {
    const uint32_t view = ctx.r4.u32, list = ctx.r5.u32;
    draw_effects.game(ctx, base);
    if (!battle(Memory{base})) return;
    const Camera camera(ctx, base);
    if (view == 0) first_view.eye = camera.eye, first_view.forward = camera.forward, PhotoSees(camera);
    if (DrawPlanetDestruction(ctx, base, list, camera) || PhotoHidesEffects()) return;
    for (uint32_t player = 0; player < 2; ++player) DrawAura(ctx, base, list, camera, player);
    for (auto& of_player : rocks) of_player.draw(ctx, base, list, camera, first_view.dark);
    rain.draw(ctx, base, list, camera);
}
Hook draw_effects{0x82244B18, DrawEffects};

// Draws the sea of a stage.
extern Hook draw_sea;
void DrawSea(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    if (const uint32_t place = memory.get(ctx.r3.u32 + 0x94)) rain.see_sea(get_float(memory, place + 0x48));
    // A mod's stage may have the middle of the sea elsewhere, and only its inner rings: rows of 68 bytes with the radius in +12.
    const auto* const stage = CurrentStage(base);
    if (!stage || !stage->water) return draw_sea.game(ctx, base);
    const auto [x, z, radius] = *stage->water;
    const uint32_t sea = ctx.r3.u32, rings = memory.get(sea + 0x130), count = memory.get(sea + 0x134);
    const uint32_t was[] = {memory.get(sea + 0x70), memory.get(sea + 0x78)};
    uint32_t inner = 0;
    while (inner < count && inner < 0x1000 && get_float(memory, rings + inner * 68 + 12) <= radius + .01f) ++inner;
    memory.set(sea + 0x70, std::bit_cast<uint32_t>(x)), memory.set(sea + 0x78, std::bit_cast<uint32_t>(z)), memory.set(sea + 0x134, std::max(inner, 1u));
    draw_sea.game(ctx, base);
    memory.set(sea + 0x70, was[0]), memory.set(sea + 0x78, was[1]), memory.set(sea + 0x134, count);
}
Hook draw_sea{0x8214B970, DrawSea};

Hook* const all[] = {&push_state, &pop_state, &view_projection, &use_texture, &queue_draw, &ray_down, &hear_place, &play_effect, &view_tick, &draw_effects, &draw_sea, &clip_percent};

}  // namespace

std::span<Hook* const> WorldEffectHooks() { return all; }
