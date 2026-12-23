#include "world_effects.h"

#include <rex/kernel/heap.h>
#include <rex/kernel/thread_state.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <optional>
#include <random>
#include <unordered_map>
#include <vector>

#include "hook.h"
#include "pc_menu.h"

namespace {

struct Vec {
    float x = 0, y = 0, z = 0;
    Vec operator+(const Vec& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec operator-(const Vec& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec operator*(float f) const { return {x * f, y * f, z * f}; }
};
float dot(const Vec& a, const Vec& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec cross(const Vec& a, const Vec& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float length(const Vec& a) { return std::sqrt(dot(a, a)); }
Vec normalized(const Vec& a) { return a * (1 / std::max(length(a), 1e-6f)); }
float clamp01(float value) { return std::clamp(value, 0.f, 1.f); }

float get_float(const Memory& memory, uint32_t at) { return std::bit_cast<float>(memory.get(at)); }
void set_float(const Memory& memory, uint32_t at, float value) { memory.set(at, std::bit_cast<uint32_t>(value)); }
Vec get_vec(const Memory& memory, uint32_t at) { return {get_float(memory, at), get_float(memory, at + 4), get_float(memory, at + 8)}; }

float smooth(float value) { return clamp01(value) * clamp01(value) * (3 - 2 * clamp01(value)); }

// Soft random hills between 0 and 1, about one per unit.
float noise(float x, float y) {
    const auto point = [](float i, float j) {
        const float wave = std::sin(i * 127.1f + j * 311.7f) * 43758.5f;
        return wave - std::floor(wave);
    };
    const float i = std::floor(x), j = std::floor(y), u = smooth(x - i), v = smooth(y - j);
    return std::lerp(std::lerp(point(i, j), point(i + 1, j), u), std::lerp(point(i, j + 1), point(i + 1, j + 1), u), v);
}

// Not the game's own random numbers: a fight online has to stay the same on both sides.
float random01() {
    static std::minstd_rand numbers{std::random_device{}()};
    return std::uniform_real_distribution<float>{}(numbers);
}

// Drawing with the game's own renderer. Coordinates are metres, as the fighters have them.
struct Corner {
    Vec at;
    uint32_t argb;
    float u = 0, v = 0;
};
Hook push_state{0x823BC1C0, nullptr}, pop_state{0x823BC258, nullptr}, view_projection{0x823BC480, nullptr}, use_texture{0x823BC330, nullptr}, queue_draw{0x823BCC20, nullptr};

uint32_t renderer_state(const Memory& memory) { return memory.get(0x8264C9D0) + 1568; }

uint32_t color(const Vec& rgb, float alpha) {
    const auto part = [](float value) { return uint32_t(clamp01(value) * 255 + .5f); };
    return part(alpha) << 24 | part(rgb.x) << 16 | part(rgb.y) << 8 | part(rgb.z);
}

enum class Shape : uint32_t { kTriangles = 3, kQuads = 6 };  // the game's numbers

// Triangles or quads into a draw list of the view that is being drawn, blended and hidden by what is nearer. Solid ones hide what is behind them.
// With no room left in this frame's memory for vertices nothing is drawn: the rest of it is for the game.
void draw(PPCContext& ctx, uint8_t* base, uint32_t list, uint32_t texture, const std::vector<Corner>& corners, Shape shape = Shape::kQuads, bool solid = false) {
    const Memory memory{base};
    const uint32_t state = renderer_state(memory), renderer = state - 1568, frame = memory.get(renderer + 20);
    const uint32_t bytes = uint32_t(corners.size()) * (texture ? 24 : 16), vertices = memory.get(frame + 16);
    const uint32_t end = memory.get(frame + 4 + memory.get(frame + 24) * 4) + memory.get(frame + 28);
    if (corners.empty() || vertices + bytes + 0x40000 > end) return;
    uint32_t out = vertices;
    for (const auto& corner : corners) {
        set_float(memory, out, corner.at.x), set_float(memory, out + 4, corner.at.y), set_float(memory, out + 8, corner.at.z), memory.set(out + 12, corner.argb);
        if (texture) set_float(memory, out + 16, corner.u), set_float(memory, out + 20, corner.v);
        out += texture ? 24 : 16;
    }
    memory.set(frame + 16, (out + 15) & ~15u);

    call(push_state, ctx, base, {});
    memory.set(state + 200, memory.get(0x8264B3E0 + (texture ? 13 : 11) * 4));  // vertex shader: position, colour (and place in the texture)
    memory.set(state + 204, memory.get(0x8264B488 + (texture ? 2 : 0) * 4));    // pixel shader: colour (x texture)
    memory.set(state + 272, texture ? 0x823C2288 : 0x823C1F48);                  // the game's function that gives them the matrix and draws
    memory.set(state + 276, (memory.get(state + 276) & ~0x3E000000u) | 0x20000000 | 3 << 26 | (solid ? 0x02000000 : 0));
    memory.set(state + 280, memory.get(state + 280) & ~0x30000000u);                            // seen from both sides
    memory.set(state + 284, (memory.get(state + 284) & ~0x023FFFFFu) | 0x02000000 | 0x4545);    // blended by alpha
    memory.set(state + 116, memory.get(state + 116) | 0x100 | 0x200 | 0x400 | 0x1000);          // these have changed
    if (texture) call(use_texture, ctx, base, {texture, 0, 1});
    const uint32_t matrix = call(view_projection, ctx, base, {state});
    PPCContext own = ctx;
    own.r3.u64 = renderer, own.r4.u64 = renderer + 32 + list * 72, own.r5.u64 = 96, own.f1.f64 = 0;
    queue_draw.game(own, base);
    const uint32_t data = memory.get(own.r3.u32 + 8);
    memory.set(data, uint32_t(shape));
    memory.set(data + 4, 0);
    memory.set(data + 8, uint32_t(corners.size()));
    memory.set(data + 12, 1);
    memory.set(data + 16, vertices);
    std::memcpy(base + data + 32, base + matrix, 64);
    call(pop_state, ctx, base, {});
}

// A texture for draw, with this colour (ARGB) at (x, y) from -1 to 1. Never freed.
uint32_t make_texture(uint8_t* base, uint32_t (*pixel)(float x, float y)) {
    constexpr uint32_t kWidth = 64;
    const Memory memory{base};
    auto* const heap = rex::kernel::ThreadState::Get()->GetAddressSpace();
    const uint32_t pixels = heap->SystemHeapAlloc(kWidth * kWidth * 4, 4096, rex::kernel::kSystemHeapPhysical), texture = heap->SystemHeapAlloc(256, 32);
    if (!pixels || !texture) return 0;
    std::memset(base + texture, 0, 256);
    memory.set(texture, 0x820DEDA0);          // the game's class for a texture
    memory.set(texture + 52, texture + 128);  // how it is read, as the game's effects do it
    memory.set(texture + 156, 0xA7280A80), memory.set(texture + 160, 0x18000000);
    memory.set(texture + 56, 3), memory.set(texture + 60, 1), memory.set(texture + 76, 0xFFFF0000), memory.set(texture + 80, 0xFFFF0000);  // Direct3D's texture
    memory.set(texture + 84, (kWidth / 32) << 22 | 2);
    memory.set(texture + 88, pixels | 2 << 6 | 6);  // 8_8_8_8
    memory.set(texture + 92, (kWidth - 1) << 13 | (kWidth - 1));
    memory.set(texture + 96, 0xC14);  // ARGB
    memory.set(texture + 104, 0x200);
    for (uint32_t y = 0; y < kWidth; ++y)
        for (uint32_t x = 0; x < kWidth; ++x) memory.set(pixels + (y * kWidth + x) * 4, pixel((x + .5f) / kWidth * 2 - 1, (y + .5f) / kWidth * 2 - 1));
    return texture;
}

// The camera of the view that is being drawn.
struct Camera {
    Vec to_x, to_y, to_w;  // the screen place of p is (dot(to_x, p) + x, dot(to_y, p) + y) / (dot(to_w, p) + w)
    float x, y, w;
    Vec eye, forward;
    float pixel;  // metres of a pixel at 720p, 1 m away

    Camera(PPCContext& ctx, uint8_t* base) {
        const Memory memory{base};
        const uint32_t at = call(view_projection, ctx, base, {renderer_state(memory)});
        const auto part = [&](uint32_t row, uint32_t column) { return get_float(memory, at + row * 16 + column * 4); };
        const auto direction = [&](uint32_t column) { return Vec{part(0, column), part(1, column), part(2, column)}; };
        to_x = direction(0), to_y = direction(1), to_w = direction(3);
        x = part(3, 0), y = part(3, 1), w = part(3, 3);
        // The eye is where all three are 0.
        const Vec a = cross(to_y, to_w), b = cross(to_w, to_x), c = cross(to_x, to_y);
        const float volume = dot(to_x, a);
        eye = (a * -x + b * -y + c * -w) * (std::abs(volume) > 1e-9f ? 1 / volume : 0);
        forward = normalized(to_w);
        pixel = 2 / (std::max(length(to_y), 1e-6f) * 720);
    }
    float depth(const Vec& p) const { return dot(to_w, p) + w; }
    bool sees(const Vec& p, float size) const {
        const float d = depth(p), room = d + size * 3;
        return d > .1f && std::abs(dot(to_x, p) + x) < room && std::abs(dot(to_y, p) + y) < room;
    }
};

// The ground: a ray straight down through the stage, from half above the middle to half below it.
Hook ray_down{0x82192398, nullptr};
struct Ground {
    Vec point, normal;
};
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

// The fight that is going on, or 0.
uint32_t battle(const Memory& memory) { return memory.get(0x8264C31C); }
uint32_t fighter(const Memory& memory, uint32_t player) {
    const uint32_t part = battle(memory) ? memory.get(battle(memory) + 0x3C) : 0;
    return part ? memory.get(part + 0x485C + player * 4) : 0;
}

// Raging Rain: it rains while a fighter is in Raging Soul. The numbers are the original port's.
class Rain {
public:
    void tick(PPCContext& ctx, uint8_t* base, bool raging, const Vec& eye, const Vec& forward) {
        const Memory memory{base};
        if (const uint32_t now = battle(memory); now != battle_) *this = {}, battle_ = now;
        if (!RagingRain()) raging = false, strength_ = 0;
        strength_ = clamp01(strength_ + (raging ? kTick / 2.5f : -kTick / 3));
        if (strength_ == 0) return splashes_.clear(), ground_.clear(), void(clock_ = 0);
        clock_ += kTick;
        sea_age_ += kTick;
        ground_.next_tick();
        for (auto& splash : splashes_) splash.age += kTick / kSplashSeconds;
        std::erase_if(splashes_, [](const Splash& splash) { return splash.age >= 1; });
        for (int wanted = int(random01() + 12.8f * strength_ / kSplashSeconds); wanted > 0 && splashes_.size() < 768; --wanted) {
            const uint32_t near_player = random01() < .6f ? 0 : uint32_t(random01() * 3);
            const uint32_t at = near_player ? fighter(memory, near_player - 1) : 0;
            const Vec middle = at ? get_vec(memory, at + 0x30) : eye + Vec{forward.x, 0, forward.z} * 10;
            const float angle = random01() * 6.2831853f, distance = (at ? 7 : 13) * std::sqrt(random01());
            auto ground = ground_.at(ctx, base, middle.x + std::cos(angle) * distance, middle.z + std::sin(angle) * distance, 60);
            if (!ground) continue;
            if (sea_age_ < .5 && ground->point.y < sea_) ground->point.y = sea_, ground->normal = {0, 1, 0};
            splashes_.push_back({*ground, .09f * (.7f + .7f * random01()), 0, random01()});
        }
    }

    void draw(PPCContext& ctx, uint8_t* base, uint32_t list, const Camera& camera) {
        if (strength_ == 0 || battle(Memory{base}) != battle_) return;
        const bool sea = sea_age_ < .5;
        if (sea && camera.eye.y < sea_) return;
        corners_.clear();
        const Vec fall = normalized(kSpeed);
        float before = 1.3f;  // the box of the layer before
        for (size_t i = 0; const auto& layer : kLayers) {
            const Vec corner = camera.eye + camera.forward * (.35f * layer.box) - Vec{.5f, .5f, .5f} * layer.box;
            for (const size_t last = i + layer.drops; i < last; ++i) {
                const Drop& drop = drops()[i];
                const float seen = clamp01((strength_ - .85f * drop.order) / .15f);
                if (seen == 0) continue;
                const float moved = float(std::fmod(clock_ * drop.speed, double(layer.box)));
                const auto place = [&](float at, float speed, float from) {
                    const float along = at * layer.box + speed * moved - from;
                    return along - layer.box * std::floor(along / layer.box);
                };
                const Vec in{place(drop.at.x, kSpeed.x, corner.x), place(drop.at.y, kSpeed.y, corner.y), place(drop.at.z, kSpeed.z, corner.z)};
                const Vec head = corner + in, tail = head - fall * (layer.length * drop.length);
                if (!camera.sees(head, layer.length) || (sea && head.y < sea_)) continue;
                const Vec to_eye = camera.eye - head;
                const float distance = length(to_eye), pixel = camera.pixel * std::max(camera.depth(head), .1f);
                const float edge = std::min({in.x, in.y, in.z, layer.box - in.x, layer.box - in.y, layer.box - in.z}) / (.12f * layer.box);
                const float width = std::clamp(layer.width, 1.1f * pixel, 3.5f * pixel);
                const float alpha = .35f * seen * clamp01(edge) * clamp01(distance / (.3f * before) - .5f) * std::min(1.f, layer.width / width);
                if (alpha < .01f) continue;
                const Vec side = normalized(cross(fall, to_eye)) * (width / 2);
                const uint32_t bright = color(kColor, alpha), clear = color(kColor, 0);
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
    static constexpr Vec kSpeed{5, -24, 2}, kColor{.75f, .82f, .92f}, kSplashColor{.78f, .85f, .95f};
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
            const uint32_t faint = color(kSplashColor, .6f * (1 - age) * seen);
            rings.insert(rings.end(), {{middle - one - other, faint, 0, 0}, {middle + one - other, faint, 1, 0}, {middle + one + other, faint, 1, 1}, {middle - one + other, faint, 0, 1}});
            for (int i = 0; i < 6; ++i) {
                const float number = seed * 97 + float(i) * .618034f, r = number - std::floor(number), angle = float(i) * 1.0471976f + seed * 6;
                const float height = 1.15f * size * ((1.9f + 1.5f * r) * age - 3.2f * age * age), half = std::max(.06f * size, .6f * pixel);
                if (height < 0) continue;
                const Vec at = middle + Vec{std::cos(angle), 0, std::sin(angle)} * (.9f * size * age * (.5f + r)) + Vec{0, height, 0};
                const Vec across = right * half, along = up * half;
                const uint32_t tint = color(kSplashColor, .55f * (1 - age * age) * seen);
                corners_.insert(corners_.end(), {{at - across - along, tint}, {at + across - along, tint}, {at + across + along, tint}, {at - across + along, tint}});
            }
        }
        if (ring) ::draw(ctx, base, list, ring, rings);
        ::draw(ctx, base, list, 0, corners_);
    }
};
Rain rain;

// Rising Rocks: stones and dust rise round a fighter who charges ki. The numbers are the original port's.
// shortcut: stones have one brown for all stages, the original takes the colour from the ground on screen; read the picture back when it bothers.
Hook hear_place{0x82189E50, nullptr}, play_effect{0x82189868, nullptr};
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
            if (rock.size > .04f && height > 0 && dim > .02f) add_flat(shadows, camera, {rock.at.x, rock.ground, rock.at.z}, (1.5f + .5f * height) * rock.size, color(kStone * (.25f * light), dim));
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
                const Vec tint{kStone.x * bright + (kStone.x + .12f) * warm, kStone.y * bright + (kStone.y + .12f) * .95f * warm, kStone.z * bright + (kStone.z + .12f) * .82f * warm};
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
            add_square(clouds, puff.at, one, other, color((kStone * 1.2f + Vec{.04f, .04f, .04f}) * light, alpha));
        }
        ::draw(ctx, base, list, stone, stones, Shape::kTriangles, true);
        ::draw(ctx, base, list, shade, shadows);
        ::draw(ctx, base, list, cloud, clouds);
    }

private:
    static constexpr float kTick = 1 / 60.f, kSize = .9f;
    static constexpr Vec kStone{.45f, .36f, .26f};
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

    static void add_square(std::vector<Corner>& corners, const Vec& middle, const Vec& one, const Vec& other, uint32_t tint) {
        corners.insert(corners.end(), {{middle - one - other, tint, 0, 0}, {middle + one - other, tint, 1, 0}, {middle + one + other, tint, 1, 1}, {middle - one + other, tint, 0, 1}});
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
    const bool first = Memory{base}.get(ctx.r3.u32) == 0;
    view_tick.game(ctx, base);
    if (!first) return;
    const Memory memory{base};
    bool raging = false;
    for (uint32_t player = 0; player < 2; ++player)
        if (const uint32_t at = fighter(memory, player)) raging |= memory.get(at + 0x1450) == 2;
    first_view.dark = clamp01(first_view.dark + (raging ? 1 : -1) / 30.f);
    rain.tick(ctx, base, raging, first_view.eye, first_view.forward);
    for (auto& of_player : rocks) of_player.tick(ctx, base, first_view.eye, first_view.forward);
}
Hook view_tick{0x8219B6C0, ViewTick};

// Queues the effects of one view: (effects, view, draw list). The world is in the list before this, the health bars come after it.
extern Hook draw_effects;
void DrawEffects(PPCContext& __restrict ctx, uint8_t* base) {
    const uint32_t view = ctx.r4.u32, list = ctx.r5.u32;
    draw_effects.game(ctx, base);
    if (!battle(Memory{base})) return;
    const Camera camera(ctx, base);
    if (view == 0) first_view.eye = camera.eye, first_view.forward = camera.forward;
    for (auto& of_player : rocks) of_player.draw(ctx, base, list, camera, first_view.dark);
    rain.draw(ctx, base, list, camera);
}
Hook draw_effects{0x82244B18, DrawEffects};

// Draws the sea of a stage.
extern Hook draw_sea;
void DrawSea(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    if (const uint32_t place = memory.get(ctx.r3.u32 + 0x94)) rain.see_sea(get_float(memory, place + 0x48));
    draw_sea.game(ctx, base);
}
Hook draw_sea{0x8214B970, DrawSea};

Hook* const all[] = {&push_state, &pop_state, &view_projection, &use_texture, &queue_draw, &ray_down, &hear_place, &play_effect, &view_tick, &draw_effects, &draw_sea};

}  // namespace

std::span<Hook* const> WorldEffectHooks() { return all; }
