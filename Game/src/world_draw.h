#pragma once
// Drawing into the 3D world of a fight with the game's own renderer.
#include <rex/kernel/heap.h>
#include <rex/kernel/thread_state.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <random>
#include <vector>

#include "hook.h"

struct Vec {
    float x = 0, y = 0, z = 0;
    Vec operator+(const Vec& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec operator-(const Vec& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec operator*(float f) const { return {x * f, y * f, z * f}; }
};
inline float dot(const Vec& a, const Vec& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec cross(const Vec& a, const Vec& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float length(const Vec& a) { return std::sqrt(dot(a, a)); }
inline Vec normalized(const Vec& a) { return a * (1 / std::max(length(a), 1e-6f)); }
inline float clamp01(float value) { return std::clamp(value, 0.f, 1.f); }

inline float get_float(const Memory& memory, uint32_t at) { return std::bit_cast<float>(memory.get(at)); }
inline void set_float(const Memory& memory, uint32_t at, float value) { memory.set(at, std::bit_cast<uint32_t>(value)); }
inline Vec get_vec(const Memory& memory, uint32_t at) { return {get_float(memory, at), get_float(memory, at + 4), get_float(memory, at + 8)}; }
inline void set_vec(const Memory& memory, uint32_t at, Vec value) { set_float(memory, at, value.x), set_float(memory, at + 4, value.y), set_float(memory, at + 8, value.z); }

inline float smooth(float value) { return clamp01(value) * clamp01(value) * (3 - 2 * clamp01(value)); }

// Soft random hills between 0 and 1, about one per unit.
inline float noise(float x, float y) {
    const auto point = [](float i, float j) {
        const float wave = std::sin(i * 127.1f + j * 311.7f) * 43758.5f;
        return wave - std::floor(wave);
    };
    const float i = std::floor(x), j = std::floor(y), u = smooth(x - i), v = smooth(y - j);
    return std::lerp(std::lerp(point(i, j), point(i + 1, j), u), std::lerp(point(i, j + 1), point(i + 1, j + 1), u), v);
}

// Not the game's own random numbers: a fight online has to stay the same on both sides.
inline float random01() {
    static std::minstd_rand numbers{std::random_device{}()};
    return std::uniform_real_distribution<float>{}(numbers);
}

// Drawing with the game's own renderer. Coordinates are metres, as the fighters have them.
struct Corner {
    Vec at;
    uint32_t argb;
    float u = 0, v = 0;
};
inline Hook push_state{0x823BC1C0, nullptr}, pop_state{0x823BC258, nullptr}, view_projection{0x823BC480, nullptr}, use_texture{0x823BC330, nullptr}, queue_draw{0x823BCC20, nullptr};

inline uint32_t renderer_state(const Memory& memory) { return memory.get(0x8264C9D0) + 1568; }

inline uint32_t color(const Vec& rgb, float alpha) {
    const auto part = [](float value) { return uint32_t(clamp01(value) * 255 + .5f); };
    return part(alpha) << 24 | part(rgb.x) << 16 | part(rgb.y) << 8 | part(rgb.z);
}

enum class Shape : uint32_t { kTriangles = 3, kQuads = 6 };  // the game's numbers
struct Look {
    Shape shape = Shape::kQuads;
    bool solid = false;  // hides what is behind it and drawn later
    bool over = false;   // is seen in front of everything that is there
    bool glow = false;   // adds its light instead of covering
    bool flat = false;   // the coordinates are pixels of a 1280 x 720 screen
};

// Triangles or quads into a draw list of the view that is being drawn, blended by alpha and hidden by what is nearer.
// With no room left in this frame's memory for vertices nothing is drawn: the rest of it is for the game.
inline void draw(PPCContext& ctx, uint8_t* base, uint32_t list, uint32_t texture, const std::vector<Corner>& corners, Look look = {}) {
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
    memory.set(state + 276, (memory.get(state + 276) & ~0x3E000000u) | 0x20000000 | (look.over ? 7 : 3) << 26 | (look.solid ? 0x02000000 : 0));
    memory.set(state + 280, memory.get(state + 280) & ~0x30000000u);                            // seen from both sides
    memory.set(state + 284, (memory.get(state + 284) & ~0x023FFFFFu) | 0x02000000 | (look.glow ? 0x4141 : 0x4545));
    memory.set(state + 116, memory.get(state + 116) | 0x100 | 0x200 | 0x400 | 0x1000);          // these have changed
    if (texture) call(use_texture, ctx, base, {texture, 0, 1});
    const uint32_t matrix = look.flat ? 0 : call(view_projection, ctx, base, {state});
    PPCContext own = ctx;
    own.r3.u64 = renderer, own.r4.u64 = renderer + 32 + list * 72, own.r5.u64 = 96, own.f1.f64 = 0;
    queue_draw.game(own, base);
    const uint32_t data = memory.get(own.r3.u32 + 8);
    memory.set(data, uint32_t(look.shape));
    memory.set(data + 4, 0);
    memory.set(data + 8, uint32_t(corners.size()));
    memory.set(data + 12, 1);
    memory.set(data + 16, vertices);
    constexpr float kFlat[16] = {1 / 640.f, 0, 0, 0, 0, -1 / 360.f, 0, 0, 0, 0, 0, 0, -1, 1, .5f, 1};
    if (look.flat) for (uint32_t i = 0; i < 16; ++i) set_float(memory, data + 32 + i * 4, kFlat[i]);
    else std::memcpy(base + data + 32, base + matrix, 64);
    call(pop_state, ctx, base, {});
}

// A place on the ground.
struct Ground {
    Vec point, normal;
};

// A texture for draw and the place of its pixels, which the caller fills: ARGB, or the compressed ones of the disc's files (DXT5, tiled). Never freed.
struct Texture {
    uint32_t at = 0, pixels = 0;
};
inline Texture new_texture(uint8_t* base, uint32_t width, uint32_t height, bool from_disc) {
    const Memory memory{base};
    auto* const heap = rex::kernel::ThreadState::Get()->GetAddressSpace();
    const uint32_t pixels = heap->SystemHeapAlloc(width * height * (from_disc ? 1 : 4), 4096, rex::kernel::kSystemHeapPhysical), texture = heap->SystemHeapAlloc(256, 32);
    if (!pixels || !texture) return {};
    std::memset(base + texture, 0, 256);
    memory.set(texture, 0x820DEDA0);          // the game's class for a texture
    memory.set(texture + 52, texture + 128);  // how it is read, as the game's effects do it
    memory.set(texture + 144, width << 16 | height);                                 // for the game's menus
    memory.set(texture + 156, from_disc ? 0xA72D4A80 : 0xA7280A80), memory.set(texture + 160, 0x18000000);
    memory.set(texture + 56, 3), memory.set(texture + 60, 1), memory.set(texture + 76, 0xFFFF0000), memory.set(texture + 80, 0xFFFF0000);  // Direct3D's texture
    memory.set(texture + 84, (from_disc ? 1u << 31 : 0) | (width / 32) << 22 | 2);
    memory.set(texture + 88, pixels | (from_disc ? 1 << 6 | 20 : 2 << 6 | 6));  // DXT5 or 8_8_8_8
    memory.set(texture + 92, (height - 1) << 13 | (width - 1));
    memory.set(texture + 96, from_disc ? 0xD10 : 0xC14);  // the order of the colours
    memory.set(texture + 104, 0x200);
    return {texture, pixels};
}

// A texture with this colour (ARGB) at (x, y) from -1 to 1.
inline uint32_t make_texture(uint8_t* base, uint32_t (*pixel)(float x, float y)) {
    constexpr uint32_t kWidth = 64;
    const Texture texture = new_texture(base, kWidth, kWidth, false);
    for (uint32_t y = 0; texture.at && y < kWidth; ++y)
        for (uint32_t x = 0; x < kWidth; ++x) Memory{base}.set(texture.pixels + (y * kWidth + x) * 4, pixel((x + .5f) / kWidth * 2 - 1, (y + .5f) / kWidth * 2 - 1));
    return texture.at;
}

inline void add_square(std::vector<Corner>& corners, const Vec& middle, const Vec& one, const Vec& other, uint32_t tint) {
    corners.insert(corners.end(), {{middle - one - other, tint, 0, 0}, {middle + one - other, tint, 1, 0}, {middle + one + other, tint, 1, 1}, {middle - one + other, tint, 0, 1}});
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

// The fight that is going on, or 0.
inline uint32_t battle(const Memory& memory) { return memory.get(0x8264C31C); }
inline uint32_t fighter(const Memory& memory, uint32_t player) {
    const uint32_t part = battle(memory) ? memory.get(battle(memory) + 0x3C) : 0;
    return part ? memory.get(part + 0x485C + player * 4) : 0;
}
