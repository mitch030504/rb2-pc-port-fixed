#include "planet_destruction.h"

#include <rex/logging/log_category.h>

#include <array>
#include <chrono>
#include <future>

#include "../../PortNative/packed_file.h"
#include "../../PortNative/texture_package.h"
#include "mods.h"
#include "pc_menu.h"

namespace {

namespace mods = rb2::modloader;

// The pictures are those of the player's disc for the screen before a fight.
enum Picture { kStars, kBlueGas, kRedGas, kPlanet, kClouds, kFlash, kWave, kBeam, kBeamTip, kLightning, kSparks, kPictures };
struct PictureFile {
    const char* package;
    int number;  // in the package
};
constexpr PictureFile kFiles[kPictures] = {{"versus_BG_space", 3}, {"versus_BG_space", 4}, {"versus_BG_space", 6}, {"versus_BG_planet", 2}, {"versus_BG_planet", 5}, {"versus_BG_planet", 1},
                                           {"versus_BG_shockwave", 0}, {"versus_BG_ef_00_000", 3}, {"versus_BG_ef_00_000", 4}, {"versus_BG_ef_00_000", 12}, {"versus_BG_ef_00_000", 18}};
struct Loaded {
    uint32_t width = 0, height = 0;
    mods::Bytes pixels;
};
using Pictures = std::array<Loaded, kPictures>;

// Throws std::runtime_error when the disc does not have them.
Pictures read_pictures() {
    const auto packages = mods::read_packed_data(ReadProgressFile(2163)), pixels = mods::read_packed_data(ReadProgressFile(2164));
    const auto part = [](const mods::PackedFile& file, const std::string& name) {
        const auto found = std::ranges::find(file.parts, name, &mods::PackedFile::Part::name);
        if (found == file.parts.end()) throw std::runtime_error("no " + name + " on this disc");
        return found->data;
    };
    Pictures pictures;
    for (int i = 0; i < kPictures; ++i) {
        mods::Bytes package = part(packages, std::string(kFiles[i].package) + ".spr");
        const mods::Bytes from = part(pixels, std::string(kFiles[i].package) + ".vram");
        mods::for_textures(package, [&, number = 0](std::string_view, const uint8_t* head) mutable {
            if (number++ != kFiles[i].number) return;
            const uint32_t at = mods::big(head + 4), width = mods::big16(head + 16), height = mods::big16(head + 18), size = width * height;
            constexpr uint8_t kDxt5 = 0x18;
            if (head[32] != kDxt5 || mods::big(head) & 0x80 || width < 128 || width > 1024 || height > 1024 || uint64_t(at) + size > from.size()) return;
            pictures[i] = {width, height, {from.begin() + at, from.begin() + at + size}};
        });
        if (pictures[i].pixels.empty()) throw std::runtime_error("another picture than expected in " + std::string(kFiles[i].package));
    }
    return pictures;
}

// Reads them in the background when they are first wanted. True once they can be drawn.
std::array<uint32_t, kPictures> textures{};
bool ready(uint8_t* base) {
    static std::future<Pictures> reading;
    static bool started = false, done = false;
    if (done || !started) {
        if (!started) reading = std::async(std::launch::async, read_pictures), started = true;
        return textures[0];
    }
    if (reading.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
    done = true;
    try {
        const Pictures pictures = reading.get();
        std::array<uint32_t, kPictures> made{};
        for (int i = 0; i < kPictures; ++i) {
            const Texture texture = new_texture(base, pictures[i].width, pictures[i].height, true);
            if (!texture.at) throw std::runtime_error("no memory left");
            std::memcpy(base + texture.pixels, pictures[i].pixels.data(), pictures[i].pixels.size());
            made[i] = texture.at;
        }
        textures = made;
    } catch (const std::exception& error) {
        REXLOG_WARN("Planet Destruction stays off: {}", error.what());
    }
    return textures[0];
}

// The rules and times are the original port's. All in ticks of the fight, 60 a second.
constexpr uint32_t kUltimate = 0xA9, kHasHit = 0x04000000;
constexpr float kMostHealth = .45f, kCutAt = 60, kFastEnd = 4;
constexpr int kLength = 299, kFadeOut = 20;
// shortcut: one place to cut for all ultimates, the original has a list for some; add one when an attack looks wrong.

class Scene {
public:
    void tick(PPCContext& ctx, uint8_t* base) {
        const Memory memory{base};
        if (const uint32_t now = battle(memory); now != battle_) *this = {}, battle_ = now;
        if (!battle_ || !fighter(memory, 0) || !fighter(memory, 1)) return;
        const auto action = [&](uint32_t player) { return memory.get(fighter(memory, player) + 0xB90); };
        ++time_;
        if (phase_ == Phase::kFades && time_ >= kFadeOut) phase_ = Phase::kNone;
        if (phase_ == Phase::kNone || phase_ == Phase::kFades) {
            const uint32_t mode = memory.get(memory.get(0x8264C384) + 16);
            if (!PlanetDestruction() || mode == 7 || mode == 8 || !ready(base)) return;  // not online: it changes how long the attack takes
            attacker_ = action(0) == kUltimate ? 0 : 1;
            if (action(attacker_) == kUltimate) phase_ = wanted(memory) ? Phase::kWaits : Phase::kNot;
            return;
        }
        const uint32_t at = fighter(memory, attacker_);
        if (action(attacker_) != kUltimate) {
            if (phase_ == Phase::kScene || phase_ == Phase::kEnds) set_speeds(memory, 1), phase_ = Phase::kFades, time_ = 0;
            else phase_ = Phase::kNone;
            return;
        }
        if (phase_ == Phase::kWaits) {
            PPCContext own = ctx;
            own.r3.u64 = at + 0x280;
            clip_percent.game(own, base);
            if (!(memory.get(at + 0xD64) & kHasHit) && own.f1.f64 < kCutAt) return;
            for (uint32_t player = 0; player < 2; ++player) {
                const float speed = get_float(memory, fighter(memory, player) + kSpeed);
                speeds_[player] = speed > 0 ? speed : 1;
            }
            phase_ = Phase::kScene, time_ = 0;
        }
        if (phase_ == Phase::kScene && time_ >= kLength) phase_ = Phase::kEnds;
        if (phase_ == Phase::kScene) set_speeds(memory, 0);
        if (phase_ == Phase::kEnds) set_speeds(memory, kFastEnd);
    }

    bool draw(PPCContext& ctx, uint8_t* base, uint32_t list, const Camera& camera) const {
        if (phase_ < Phase::kScene || battle(Memory{base}) != battle_) return false;
        // Places on the screen: x and y in halves of its height, from the middle; the depth in metres.
        const Vec right = normalized(camera.to_x), up = normalized(camera.to_y);
        const float tall = length(camera.to_w) / length(camera.to_y), wide = length(camera.to_y) / length(camera.to_x);
        const auto place = [&](float x, float y, float depth = 5) { return camera.eye + (camera.forward + right * (x * tall) + up * (y * tall)) * depth; };
        std::vector<Corner> corners;
        const auto show = [&](uint32_t texture, Look look) { look.over = true, ::draw(ctx, base, list, texture, corners, look), corners.clear(); };
        const auto add = [&](float x, float y, float size, float turn, uint32_t tint, float stretch = 1) {
            const float c = std::cos(turn) * size * tall * 5, s = std::sin(turn) * size * tall * 5;
            add_square(corners, place(x, y), (right * c + up * s) * stretch, right * s - up * c, tint);
        };
        const auto cover = [&](const Vec& rgb, float alpha) {
            const uint32_t tint = color(rgb, alpha);
            const float x = wide * 1.05f, y = 1.05f;
            corners = {{place(-x, y, 1), tint}, {place(x, y, 1), tint}, {place(x, -y, 1), tint}, {place(-x, -y, 1), tint}};
            show(0, {.solid = true});  // always the same look: another one would take a moment to be made the first time
        };
        if (phase_ == Phase::kFades) return cover({1, 1, 1}, 1 - float(time_) / kFadeOut), false;
        const float t = float(std::min(time_, phase_ == Phase::kEnds ? kLength : kLength - 1));

        cover({0, 0, .015f}, 1);
        const float drift = t / kLength;
        for (int column = -2; column <= 2; ++column)
            for (int row = -1; row <= 1; ++row) add(float(column) * 2.4f - .25f * drift, float(row) * 1.2f, .6f, 0, ~0u, 2);
        show(textures[kStars], {.glow = true});
        add(-.5f - .1f * drift, .1f, 2.4f, .2f * drift, ~0u);
        show(textures[kBlueGas], {.glow = true});
        add(-.9f - .15f * drift, -.5f, 1.5f, -.3f * drift, color({1, 1, 1}, .55f));
        show(textures[kRedGas], {.glow = true});

        const float radius = std::lerp(.42f, .6f, smooth(drift)), x = .62f, y = .12f;
        constexpr float kInPicture = .31f;  // the planet's radius in it, the width is 1
        const float shake = .012f * power_at(t) * (float(time_ % 4) - 1.5f);
        add(x + shake, y - shake, .5f * radius / kInPicture, 0, ~0u);
        show(textures[kPlanet], {});
        add(x + shake, y - shake, .5f * radius / kInPicture, .5f * drift, color({1, 1, 1}, .8f));
        show(textures[kClouds], {.glow = true});

        // The beam flies from beside the eye to the planet.
        const float hit_x = x - .25f * radius, hit_y = y - .1f * radius;
        if (beam_) {
            const Vec from = place(-1.3f * wide, -1.5f, 1.2f), to = place(hit_x, hit_y, 12);
            const float reach = smooth(clamp01(t / kImpact)), gone = clamp01((t - 230) / 30);
            const Vec along = to - from;
            const float thick = tall * (.95f + .1f * std::sin(t * 1.9f)) * (1 - gone);
            const auto rib = [&](float at, float u, size_t side) {
                const Vec middle = from + along * at, half = normalized(cross(along, camera.eye - middle)) * (side ? thick : -thick);
                corners.push_back({middle + half, ~0u, u, float(side)});
            };
            constexpr int kParts = 24;
            const float tip = std::max(0.f, reach - .08f);
            for (int i = 0; i < kParts; ++i) {
                const float a = tip * float(i) / kParts, b = tip * float(i + 1) / kParts;
                rib(a, 0, 0), rib(b, 1, 0), rib(b, 1, 1), rib(a, 0, 1);
            }
            if (gone < 1) show(textures[kBeam], {.glow = true});
            rib(tip, 1, 0), rib(reach, 0, 0), rib(reach, 0, 1), rib(tip, 1, 1);
            if (gone < 1) show(textures[kBeamTip], {.glow = true});
        }

        if (const float power = power_at(t); power > 0) {
            const float since = t - impact();
            for (int i = 0; i < 6; ++i) {
                const float age = (since - float(i) * 38) / 55;
                if (age > 0 && age < 1) add(hit_x, hit_y, .1f + 2.2f * age, float(i), color({1, 1, 1}, .8f * (1 - age)));
            }
            show(textures[kWave], {.glow = true});
            for (int i = 0; i < 3; ++i) add(hit_x, hit_y, radius * (.35f + .3f * float(i)) * (.6f + .6f * power), float((time_ / 3 * 7 + i * 5) % 13), color({.7f, .9f, 1}, .9f));
            show(textures[kLightning], {.glow = true});
            // 4 x 4 pictures of flying sparks.
            const int frame = int(since / 3) % 16;
            add(hit_x, hit_y, .5f + .5f * power, 0, ~0u);
            for (auto& corner : corners) corner.u = (corner.u + float(frame % 4)) / 4, corner.v = (corner.v + float(frame / 4)) / 4;
            show(textures[kSparks], {.glow = true});
            add(hit_x, hit_y, .25f + .75f * power + 3 * smooth((t - 215) / 70) + .03f * std::sin(t * 1.7f), 0, ~0u);
            show(textures[kFlash], {.glow = true});
        }
        if (const float white = std::max({1 - t / 24, clamp01((t - 240) / 50), 0.f}); white > 0) cover({1, 1, 1}, white);
        return true;
    }

private:
    static constexpr uint32_t kSpeed = 0xA04;
    static constexpr float kImpact = 55;
    enum class Phase { kNone, kNot, kWaits, kScene, kEnds, kFades };  // kNot: this ultimate goes on as usual

    uint32_t battle_ = 0, attacker_ = 0;
    Phase phase_ = Phase::kNone;
    int time_ = 0;  // in the phase; kEnds goes on from kScene
    float speeds_[2] = {1, 1};
    bool beam_ = true;

    float impact() const { return beam_ ? kImpact : 20; }
    float power_at(float t) const { return clamp01((t - impact()) / 180); }

    void set_speeds(const Memory& memory, float factor) const {
        for (uint32_t player = 0; player < 2; ++player) set_float(memory, fighter(memory, player) + kSpeed, speeds_[player] * factor);
    }

    // Whether this ultimate gets the scene, and which: one with blows does not, one that explodes has no beam.
    bool wanted(const Memory& memory) {
        const uint32_t at = fighter(memory, attacker_), fight = memory.get(battle_ + 0x3C), victim = 1 - attacker_;
        const uint32_t kind = memory.get(at + 0xD48), member = memory.get(memory.get(fight + 0x487C + victim * 4) + 0x1C);
        if (memory.get(at + 0xD40) != 4 || !kind || member > 4) return false;
        const uint8_t type = memory.base[kind], part = memory.base[kind + 1];
        if ((type == 4 && part != 11) || type == 10) return false;
        beam_ = type != 4;
        const uint32_t health = fight + victim * 0xB85C + member * 0x24DC + 0x4924;
        return float(int32_t(memory.get(health + 0x2C))) < kMostHealth * float(int32_t(memory.get(health + 0x28)));
    }
} scene;

}  // namespace

void TickPlanetDestruction(PPCContext& ctx, uint8_t* base) { scene.tick(ctx, base); }
bool DrawPlanetDestruction(PPCContext& ctx, uint8_t* base, uint32_t list, const Camera& camera) { return scene.draw(ctx, base, list, camera); }
