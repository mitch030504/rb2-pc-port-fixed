// Plays made-up .xv2fx files whose pictures can be worked out by hand, and damaged ones.
#undef NDEBUG
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <stdexcept>
#include <string>

#include "own_effects.h"

using namespace rb2::modloader;

struct Writer {
    Bytes bytes;
    template <typename... T>
    Writer& put(const T&... values) {
        ((bytes.resize(bytes.size() + sizeof values), std::memcpy(bytes.data() + bytes.size() - sizeof values, &values, sizeof values)), ...);
        return *this;
    }
    Writer& add(const Bytes& more) {
        bytes.insert(bytes.end(), more.begin(), more.end());
        return *this;
    }
};

struct Node {
    Bytes bytes = Bytes(0x128);
    template <typename... T>
    Node& set(size_t at, const T&... values) {
        ((std::memcpy(bytes.data() + at, &values, sizeof values), at += sizeof values), ...);
        return *this;
    }
};
using U8 = uint8_t;
using U32 = uint32_t;

// A quad that looks at the camera, lives 10 frames, is 1 large and white; curve 0 is 0 and curve 1 is 1.
Node particle() {
    Node node;
    node.set(0, U8(2)).set(0x18, U32(10)).set(0x28, U32(1)).set(0xac, U32(1), U32(1), U32(1), U32(1), U32(1), U32(1));
    return node;
}
Node emitter(U32 children) {
    Node node;
    return node.set(0, U8(1)).set(0x18, U32(100)).set(0x20, U32(100)).set(0x28, U32(1)).set(0x30, U32(1), children);
}

struct Effect {
    std::vector<Node> nodes;
    Writer curves, keys, shapes, cones, frames, modifiers, models;
    U32 roots = 1, flags = 0, version = 3;
    int32_t stop = -1;
    float scale_to = 1, glare = 0;

    Effect() { curve({0, 0, 0, 0}), curve({1, 1, 1, 1}); }
    U32 curve(const std::array<float, 4>& value) {
        curves.put(U32(0), U32(0), value);
        return U32(curves.bytes.size() / 24 - 1);
    }
    U32 curve(const std::vector<std::array<float, 5>>& points, U8 smooth = 1) {
        curves.put(U32(keys.bytes.size() / 20), uint16_t(points.size()), U8(1), smooth, std::array<float, 4>{});
        for (const auto& point : points) keys.put(point);
        return U32(curves.bytes.size() / 24 - 1);
    }
    // It is twice as large in the game, and has a picture for each of the places 0 and 3.
    Bytes write() const {
        const auto count = [](const Writer& table, size_t size) { return U32(table.bytes.size() / size); };
        Writer out;
        out.put(U32(0x46325658), version, U32(0x12345678), U32(1), U32(nodes.size()), count(curves, 24), count(keys, 20), count(shapes, 8), count(cones, 16), count(frames, 20), count(modifiers, 12));
        out.put(2.f, 1.f, 1.f, 1.f, glare, 1.5f, 1.f, 1.f, 1.f, 0.f, 1.f, 1.f);
        out.put(U32(0), roots, 1.f, scale_to).add(Bytes(36)).put(stop, flags);
        for (const Node& node : nodes) out.add(node.bytes);
        for (const Writer* table : {&curves, &keys, &shapes, &cones, &frames, &modifiers}) out.add(table->bytes);
        out.put(U32(2), U32(0), U32(1), U32(1), U32(0x04030201), U32(3), U32(2), U32(1), U32(5), U32(6));
        return out.add(models.bytes).bytes;
    }
};

bool near(float a, float b) { return std::abs(a - b) < 1e-4f; }
template <size_t N>
bool near(const std::array<float, N>& a, const std::array<float, N>& b) {
    for (size_t i = 0; i < N; ++i)
        if (!near(a[i], b[i])) return false;
    return true;
}
const Matrix kHere{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 10, 20, 30, 1}, kEye{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

std::vector<EffectDraw> played(const Effect& effect, float age, U32 seed = 1) {
    OwnEffectRun run(OwnEffect(effect.write()), 0, seed);
    run.step(age, kHere);
    return run.draw(kEye);
}
bool refused(const Bytes& file) {
    try {
        OwnEffect effect(file);
    } catch (const std::runtime_error&) {
        return true;
    }
    return false;
}

void check_quads() {
    Effect effect;
    const U32 size = effect.curve({{0, 1, 0, 0, 0}, {1, 3, 0, 0, 0}}), colour = effect.curve({1, .5f, .25f, 0}), alpha = effect.curve({{0, 0, 0, 0, 0}, {1, 1, 0, 0, 0}});
    effect.nodes = {particle().set(0xbc, size).set(0xac, colour).set(0xb4, alpha).set(0x89, U8(3))};
    const OwnEffect file(effect.write());
    assert(file.number() == 0x12345678 && file.parts() == 1 && file.images().size() == 2 && file.images()[1].width == 2 && file.images()[1].data.size() == 8 && file.images()[0].format == 28);
    assert(played(effect, 0).empty());
    // The sixth frame is the middle of its life.
    const auto draws = played(effect, 6);
    assert(draws.size() == 1 && draws[0].image == 1 && draws[0].blend == 0 && !draws[0].writes_depth && draws[0].tests_depth && draws[0].edges == 10);
    const auto& corners = draws[0].corners;
    assert(corners.size() == 6);
    // 2 to each side: what looks at the camera does not get the size of the file, as in the original.
    assert(near(corners[0].at, {12, 22, 30}) && near(corners[1].at, {8, 22, 30}) && near(corners[2].at, {8, 18, 30}) && near(corners[5].at, {12, 18, 30}));
    assert(near(corners[0].colour, {1, .5f, .25f, .5f}) && near(corners[0].uv, {0, 0}) && near(corners[1].uv, {1, 0}) && near(corners[2].uv, {1, 1}) && near(corners[5].uv, {0, 1}));
    assert(played(effect, 10).size() == 1 && played(effect, 11).empty());

    // A step curve keeps the value; a time that is a key's own takes that.
    effect.nodes[0].set(0xbc, effect.curve({{0, 1, 0, 0, 0}, {.5f, 2, 0, 0, 0}, {1, 3, 0, 0, 0}}, 0));
    assert(near(played(effect, 5)[0].corners[0].at, {11, 21, 30}) && near(played(effect, 6)[0].corners[0].at, {12, 22, 30}) && near(played(effect, 10)[0].corners[0].at, {12, 22, 30}));

    // A repeating one goes on until the part stops; with the soft end it only does not start again.
    effect.nodes[0].set(4, U32(1));
    effect.stop = 14;
    assert(played(effect, 14).size() == 1 && played(effect, 15).empty());
    effect.nodes[0].set(8 + 4, U32(3));  // a delay
    assert(played(effect, 3).empty() && played(effect, 4).size() == 1);

    // Another blend, none, and the first number of the seed as the size.
    effect = {};
    effect.scale_to = 3;
    effect.nodes = {particle().set(0x8a, int8_t(-2))};
    const float random = 1 + 2 * float(uint32_t(std::mt19937(77)()) >> 8) / 16777216;
    const auto taken = played(effect, 1, 77);
    assert(taken[0].blend == 2 && near(taken[0].corners[0].at, {10 + random, 20 + random, 30}));
    effect.nodes[0].set(0x8a, int8_t(-1));
    assert(played(effect, 1).empty());

    // The glare is one more picture, 1.5 times as large, that is added.
    effect = {};
    effect.glare = .5f;
    effect.nodes = {particle().set(0x11c, 1.f, .5f, 0.f)};
    const auto glare = played(effect, 1);
    assert(glare.size() == 2 && glare[0].blend == 0 && glare[1].blend == 1 && near(glare[1].corners[0].at, {11.5f, 21.5f, 30}) && near(glare[1].corners[0].colour, {.5f, .25f, 0, 1}));
}

void check_picture_edges() {
    Effect effect;
    effect.frames.put(0.f, .5f, 0.f, 1.5f, 1.f).put(0.f, 0.f, 0.f, .5f, .5f);
    effect.nodes = {particle().set(0x8b, U8(1)).set(0xe0, U8(2)).set(0xe2, U8(1)).set(0xec, U32(0), U32(2))};
    // From half of the first picture to the end of the second, which is mirrored: cut at a third.
    const auto corners = played(effect, 1)[0].corners;
    assert(corners.size() == 12);
    assert(near(corners[0].uv, {.5f, 0}) && near(corners[1].uv, {1, 0}) && near(corners[6].uv, {1, 0}) && near(corners[7].uv, {0, 0}));
    assert(near(corners[1].at, {11 - 2.f / 3, 21, 30}) && near(corners[6].at, corners[1].at));
    effect.nodes[0].set(0xe2, U8(0));
    assert(near(played(effect, 1)[0].corners[6].uv, {0, 0}) && near(played(effect, 1)[0].corners[7].uv, {1, 0}));
    effect.nodes[0].set(0xe2, U8(2));
    assert(played(effect, 1)[0].corners.size() == 6 && near(played(effect, 1)[0].corners[1].uv, {1, 0}));
    // The second frame comes when the first was there for longer than its time.
    assert(near(played(effect, 2)[0].corners[2].uv, {.5f, .5f}));
}

void check_emitters() {
    // Two of three at once, 2 above the middle, moving 1 per frame and faster by the modifier.
    Effect effect;
    const U32 speed = effect.curve({60, 0, 0, 0}), distance = effect.curve({2, 0, 0, 0}), pull = effect.curve({0, 3600, 0, 0});
    effect.nodes = {emitter(1).set(2, U8(1)).set(0x28, U32(3)).set(0x5c, distance, speed), particle().set(0x14, U32(2))};
    const auto draws = played(effect, 3);
    assert(draws.size() == 1 && draws[0].corners.size() == 12 && near(draws[0].corners[0].at, {11, 20 + 2 * (2 + 3) + 1, 30}));
    effect.modifiers.put(U32(0), pull, U32(1)).put(U32(1), pull, U32(1));
    effect.nodes[1].set(0x114, U32(0), U32(2));
    assert(near(played(effect, 3)[0].corners[0].at, {11, 20 + 2 * (2 + (2 + 3 + 4)) + 1, 30}));

    // On the edge of a circle of 3 in steps of a quarter, tilted by 90 degrees to the outside: every frame one more, 2 further out.
    effect = {};
    const U32 three = effect.curve({3, 0, 0, 0}), right = effect.curve({90, 0, 0, 0}), two = effect.curve({2, 0, 0, 0});
    effect.nodes = {emitter(1).set(2, U8(1)).set(8, U32(4)).set(0x20, U32(0)).set(0x58, U8(1)).set(0x5c, two).set(0x64, three).set(0x6c, right).set(0x84, .25f), particle()};
    const auto round = played(effect, 2);
    assert(round[0].corners.size() == 12);
    assert(near(round[0].corners[0].at, {10 - 2 * 5 + 1, 21, 30}) && near(round[0].corners[6].at, {11, 21, 30 - 2 * 5}));
}

void check_strips() {
    // As they are turned themselves: a strip along x with half its height to each side, and a tube's side.
    Effect effect;
    const U32 sides = effect.curve({3, .5f, 0, 0});
    effect.shapes.put(0.f, 0.f, 1.f, 0.f, 3.f, 0.f);
    effect.nodes = {particle().set(1, U8(1)).set(3, U8(2)).set(4, U32(4 | 8)).set(0xc0, sides).set(0xb0, U32(0)).set(0xf4, U32(0), U32(3))};
    const auto strip = played(effect, 1)[0].corners;
    assert(strip.size() == 12);
    assert(near(strip[0].at, {10, 21, 30}) && near(strip[1].at, {10 - 2 * 3, 21, 30}) && near(strip[2].at, {4, 19, 30}) && near(strip[7].at, {10 - 2 * 9, 21, 30}));
    assert(near(strip[1].uv, {1.f / 3, 0}) && near(strip[7].uv, {1, 0}) && near(strip[0].colour, {1, 1, 1, 1}) && near(strip[2].colour, {0, 0, 0, 1}));

    effect.cones.put(1.f, 2.f, 1.f, 0.f, .5f, 1.f, 0.f, 1.f);
    effect.nodes[0].set(1, U8(2)).set(0x10c, U32(0), U32(2));
    const auto cone = played(effect, 1)[0].corners;
    assert(cone.size() == 6);
    // Right 3 * 1, left 1 * 2, up .5; then moved by 3, right 1.5, left 1 and as long as it is wide.
    assert(near(cone[0].at, {10 - 6, 20, 29}) && near(cone[1].at, {10 + 4, 20, 29}) && near(cone[2].at, {10 - 4, 26, 30}) && near(cone[5].at, {10 - 9, 26, 30}));
}

Effect with_model() {
    Effect effect;
    effect.nodes = {particle()};
    effect.version = 4;
    Writer& out = effect.models;
    const auto text = [&](const std::string& name) { out.put(U8(name.size())).add(Bytes(name.begin(), name.end())); };
    out.put(U32(1), U32(1), U8(7), U32(2), U8(7), U8(7));
    out.put(U32(1), U32(0), U8(1), U8(1), U8(0), U8(0), U32(2));
    text("g_MaterialCol0_VS"), out.put(.5f, 1.f, 1.f, 1.f), text("g_TexScroll0_VS"), out.put(.25f, 0.f, 0.f, 0.f);
    out.put(U32(1), U32(1), U32(1), U32(0x0a0b0c0d));
    out.put(U32(1), U32(2));  // a bone at (0, 1, 0) and one below it, half a turn around y
    out.put(int32_t(-1), 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 1.f, 1.f, 1.f).put(int32_t(0), 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 1.f, 1.f, 1.f);
    out.put(U32(1), U32(1), U32(0), int32_t(0), U32(0), U32(0), U32(3));
    for (const auto& [x, y] : {std::pair{0.f, 0.f}, {1.f, 0.f}, {0.f, 1.f}}) out.put(x, y, 0.f, 0.f, 0.f, -1.f, 1.f, .5f, 1.f, 1.f, x, y);
    out.put(U32(3), U32(0), U32(1), U32(2));
    out.put(U32(0), U32(20), U32(2));
    out.put(U8(0), U8(0), U8(0), U8(0), U32(1), U32(2)).put(0.f, 0.f, 0.f, U32(0), 10.f, 5.f, 0.f, U32(0));   // the second bone goes along x
    out.put(U8(1), U8(4), U8(0), U8(0), U32(0), U32(2)).put(0.f, 0.f, 0.f, U32(1), 10.f, 1.f, 0.f, U32(0));  // and the picture, slowly at first
    out.put(U32(1), U32(0), U32(0), U32(0), 0.f, 0.f, 2.f);
    return effect;
}

void check_models() {
    // At frame 3 the model, twice as fast, is at 6. Half a turn of the file and half a turn of the bone leave x as it is.
    const Effect effect = with_model();
    const auto draws = played(effect, 3);
    assert(draws.size() == 1 && draws[0].image == 2 && draws[0].blend == 1 && draws[0].edges == 0 && draws[0].corners.size() == 3);
    const auto& corners = draws[0].corners;
    assert(near(corners[0].at, {10 - 2 * 3, 22, 30}) && near(corners[1].at, {6, 22, 30}) && near(corners[2].at, {4, 24, 30}));
    assert(near(corners[0].colour, {.5f, .5f, 1, 1}) && near(corners[1].uv, {1 + .36f, 0}));
    // Its back is not drawn, nor is it after its last frame.
    Matrix behind = kEye;
    behind[14] = -100;
    OwnEffectRun run(OwnEffect(effect.write()), 0, 1);
    run.step(3, kHere);
    assert(run.draw(behind).empty());
    assert(played(effect, 9.9f).size() == 1 && played(effect, 10).empty());
}

void check_damage() {
    Effect effect = with_model();
    effect.nodes[0].set(4, U32(1));
    const Bytes models = effect.write();
    assert(!refused(models));
    for (size_t size = 0; size < models.size(); ++size) assert(refused(Bytes(models.begin(), models.begin() + ptrdiff_t(size))));

    // One of each kind below an emitter.
    Effect many;
    many.shapes.put(0.f, 0.f, 1.f, 0.f, 3.f, 1.f, 0.f, 0.f);
    many.cones.put(1.f, 2.f, 1.f, 0.f, .5f, 1.f, 0.f, 1.f);
    many.frames.put(0.f, .5f, 0.f, 1.5f, 1.f).put(0.f, 0.f, 0.f, .5f, .5f);
    many.modifiers.put(U32(0), U32(1), U32(1));
    const U32 size = many.curve({{0, 1, 1, 0, 0}, {1, 3, 2, 0, 0}});
    many.nodes = {emitter(3).set(0x20, U32(3)).set(0x60, size),
                  particle().set(0x8b, U8(1)).set(0xe0, U8(2)).set(0xec, U32(0), U32(2)).set(0xbc, size),
                  particle().set(1, U8(1)).set(0xf4, U32(0), U32(4)).set(0x114, U32(0), U32(1)),
                  particle().set(1, U8(2)).set(0xfc, U32(5)).set(0x10c, U32(0), U32(2))};
    many.glare = 1;
    const Bytes particles = many.write();
    // Started twice by then: a quad in two pieces and one in its second frame, two rings of three sides, two cones of one.
    assert(played(many, 5).size() == 1 && played(many, 5)[0].corners.size() == 6 * (2 + 1 + 2 * 3 + 2));

    Effect circle = many;
    circle.nodes[3].set(0x30, U32(1), U32(1)), circle.nodes[1].set(0x30, U32(3), U32(1));
    assert(refused(circle.write()));

    std::mt19937 random(1);
    size_t good = 0;
    for (int i = 0; i < 6000; ++i) {
        Bytes file = i % 2 ? models : particles;
        for (uint32_t left = 1 + random() % 4; left; --left) {
            const size_t at = random() % file.size();
            if (random() % 2) file[at] = uint8_t(random());
            else std::memcpy(file.data() + std::min(at / 4 * 4, file.size() - 4), std::array{0u, 1u, 0xffffffffu, 0x7fffffffu, 0x7f7fffffu, 0x7f800000u, 0x100000u}.data() + random() % 7, 4);
        }
        try {
            const OwnEffect effect(file);
            OwnEffectRun run(effect, 0, 1);
            for (const float age : {1.f, 2.5f, 12.f}) {
                run.step(age, kHere);
                for (const EffectDraw& draw : run.draw(kEye)) {
                    assert(draw.image >= 0 && size_t(draw.image) < effect.images().size() && draw.blend >= 0 && draw.blend <= 2 && draw.corners.size() % 3 == 0);
                    for (const EffectCorner& corner : draw.corners) assert(std::isfinite(corner.at[0] + corner.uv[0]) && corner.colour[3] >= 0 && corner.colour[3] <= 1);
                }
            }
            ++good;
        } catch (const std::runtime_error&) {}
    }
    assert(good > 1000 && good < 5000);
}

int main() {
    check_quads();
    check_picture_edges();
    check_emitters();
    check_strips();
    check_models();
    check_damage();
    std::puts("effects of this port's original: ok");
}
