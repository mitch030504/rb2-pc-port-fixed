#include "planet_destruction.h"

#include <rex/logging/log_category.h>

#include <array>
#include <chrono>
#include <future>

#include "../../PortNative/packed_file.h"
#include "../../PortNative/picture.h"
#include "../../PortNative/texture_package.h"
#include "mods.h"
#include "own_sound.h"
#include "pc_menu.h"
#include "space_film.h"
#include "tag_team.h"

namespace {

namespace mods = rb2::modloader;

// The pictures are those of the player's disc for the screen before a fight.
enum Picture { kStars, kBlueGas, kRedGas, kPlanet, kClouds, kFlash, kWave, kBeam, kBeamTip, kLightning, kSparks, kPictures };
enum { kSky = kPictures, kGlobe, kAllPictures };  // of a mod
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
using Pictures = std::array<Loaded, kAllPictures>;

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
    if (const auto& file = GetFeatures().space; !file.empty()) try {
        constexpr uint32_t kSide = 1024;
        const mods::Bytes both = mods::read_picture(file, 2 * kSide, 1536);
        for (const int i : {kSky, kGlobe}) {
            pictures[i] = {kSide, kSide, mods::Bytes(kSide * kSide * 4)};
            for (uint32_t y = 0; y < kSide; ++y) std::copy_n(both.begin() + ptrdiff_t((y * 2 + (i == kGlobe)) * kSide * 4), kSide * 4, pictures[i].pixels.begin() + ptrdiff_t(y * kSide * 4));
        }
    } catch (const std::exception& error) {
        REXLOG_WARN("Planet Destruction keeps its own sky: {}", error.what());
    }
    return pictures;
}

// Reads them in the background once the effect is switched on: a fight of many leaves no memory for them. True once they can be drawn.
std::array<uint32_t, kAllPictures> textures{};
std::array<Texture, kAllPictures> made{};
bool done = false, lent = false;
bool ready(uint8_t* base) {
    static std::future<Pictures> reading;
    static Pictures pictures;  // stay for after a Battle Royale
    static bool started = false;
    static std::chrono::steady_clock::time_point next_try{};
    if (!started) reading = std::async(std::launch::async, read_pictures), started = true;
    if (done || lent) return textures[0];
    if (reading.valid()) {
        if (reading.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
        try {
            pictures = reading.get();
        } catch (const std::exception& error) {
            REXLOG_WARN("Planet Destruction stays off: {}", error.what());
            return done = true, false;
        }
    }
    const auto now = std::chrono::steady_clock::now();
    if (now < next_try) return textures[0];
    done = true;
    for (int i = 0; i < kAllPictures; ++i) {
        if (pictures[i].pixels.empty() || made[i].at) continue;
        const Texture texture = new_texture(base, pictures[i].width, pictures[i].height, i < kPictures);
        if (!texture.at) {
            if (next_try == decltype(next_try){}) REXLOG_WARN("Planet Destruction waits for memory");
            next_try = now + std::chrono::seconds(10), done = false;
            break;
        }
        std::memcpy(base + texture.pixels, pictures[i].pixels.data(), pictures[i].pixels.size());
        made[i] = texture;
    }
    if (made[kPictures - 1].at) std::ranges::transform(made, textures.begin(), &Texture::at);  // those of a mod may come later
    return textures[0];
}

// The rules and times are the original port's. All in ticks of the fight, 60 a second.
constexpr uint32_t kUltimate = 0xA9, kHasHit = 0x04000000;
constexpr int kLength = 299, kFadeOut = 20;

// Ultimates whose colour or course differs: character and attack as in the disc's file names, whether a beam flies, where in the clip it cuts.
struct Ultimate {
    uint32_t character, attack;
    bool beam;
    Vec tint;
    float cut = 0;  // percent, 0 as for the others
};
constexpr Vec kBlue{.45f, .75f, 1}, kPale{.55f, .85f, 1}, kGold{1, .82f, .3f}, kOrange{1, .55f, .15f};
constexpr Ultimate kUltimates[] = {
    {0, 10, false, kPale, 47}, {0, 11, false, kPale}, {0, 12, false, kPale}, {1, 7, true, kBlue}, {2, 7, true, kBlue}, {3, 7, true, kBlue}, {7, 7, true, kBlue}, {8, 6, true, kBlue}, {9, 6, true, kBlue},
    {10, 6, true, kBlue}, {11, 7, false, {.85f, 1, .5f}}, {13, 6, false, {1, .85f, .4f}}, {16, 6, true, {.55f, .6f, 1}}, {19, 6, true, kGold, 31}, {20, 6, true, kGold, 31}, {24, 7, false, kBlue},
    {34, 5, true, {.35f, .7f, 1}}, {37, 6, false, kBlue}, {51, 9, false, {1, .2f, .12f}}, {61, 6, true, kBlue}, {64, 7, true, kBlue}, {66, 9, false, {1, .45f, .75f}}, {75, 8, false, kOrange},
    {80, 6, false, kOrange}, {81, 7, false, kOrange}, {86, 7, true, {.6f, .9f, .4f}}, {92, 6, true, {1, .45f, .15f}}, {99, 6, false, {.6f, 1, .5f}}};

class Scene {
public:
    void tick(PPCContext& ctx, uint8_t* base) {
        const Memory memory{base};
        if (const uint32_t now = battle(memory); now != battle_) EndSpaceFilm(ctx, base), *this = {}, battle_ = now;
        if (!battle_ || !fighter(memory, 0) || !fighter(memory, 1)) return;
        play();
        const auto action = [&](uint32_t player) { return memory.get(fighter(memory, player) + 0xB90); };
        ++time_;
        if (phase_ == Phase::kFades && time_ >= kFadeOut) phase_ = Phase::kNone;
        if (phase_ == Phase::kNone || phase_ == Phase::kFades) {
            const uint32_t mode = battle_mode(memory);
            if (!PlanetDestruction() || mode == 7 || mode == 8 || !ready(base)) return;  // not online: it changes how long the attack takes
            attacker_ = action(0) == kUltimate ? 0 : 1;
            sound_ = {};
            if (action(attacker_) == kUltimate) phase_ = FightsOther(attacker_) && wanted(memory) ? Phase::kWaits : Phase::kNot;
            return;
        }
        const uint32_t at = fighter(memory, attacker_);
        if (action(attacker_) != kUltimate) {
            if (phase_ == Phase::kScene || phase_ == Phase::kEnds) set_speeds(memory, 1), EndSpaceFilm(ctx, base), phase_ = Phase::kFades, time_ = 0;
            else phase_ = Phase::kNone;
            return;
        }
        if (phase_ == Phase::kWaits) {
            PPCContext own = ctx;
            own.r3.u64 = at + 0x280;
            clip_percent.game(own, base);
            if (!(memory.get(at + 0xD64) & kHasHit) && own.f1.f64 < cut_) return;
            for (uint32_t player = 0; player < 2; ++player) {
                const float speed = get_float(memory, fighter(memory, player) + kSpeed);
                speeds_[player] = speed > 0 ? speed : 1;
            }
            phase_ = Phase::kScene, time_ = 0;
            if (textures[kSky] && textures[kGlobe]) StartSpaceFilm(ctx, base, {beam_, character_, memory.get(at + 0xD44), attacker_, tint_, textures[kSky], textures[kGlobe]});
        }
        if (phase_ == Phase::kScene && time_ >= kLength) phase_ = Phase::kEnds;
        if (phase_ == Phase::kScene) set_speeds(memory, 0);
        if (phase_ == Phase::kScene && time_ == int(impact()) && sound_.first && course().sounds.empty()) {
            PPCContext own = ctx;
            own.r3.u64 = memory.get(memory.get(0x8264C318) + 4), own.r4.u64 = sound_.first, own.r5.u64 = sound_.second, own.r9.u64 = own.r10.u64 = 0;
            own.f1.f64 = 1, own.f2.f64 = own.f3.f64 = 0;
            play_effect.game(own, base);
        }
        if (phase_ == Phase::kScene)
            for (const auto& sound : course().sounds)
                if (sound.tick == time_) playing_.push_back({&sound, 0});
        if (phase_ == Phase::kEnds) set_speeds(memory, GetFeatures().resume_speed);
        TickSpaceFilm(memory, time_);
    }

    // The attacks' own banks are behind those of the game and the fighters. The last sound before the cut is the attack's hit: the planet gets it again.
    void remember(uint32_t bank, uint32_t id) {
        if (phase_ == Phase::kWaits && bank > 4) sound_ = {bank, id};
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
        const auto flash = [&] {
            if (const float white = std::max({1 - t / std::max(1.f, GetFeatures().flash_frames), clamp01((t - 240) / 50), 0.f}); white > 0) cover({1, 1, 1}, white);
            return true;
        };
        if (SpaceFilmRuns()) return flash();  // the rest is drawn already

        cover({0, 0, .015f}, 1);
        const float drift = t / kLength;
        const auto& set = GetFeatures();
        const auto grey = [](float light) { return color(Vec{1, 1, 1} * std::min(light, 1.f), 1); };
        const bool own_sky = textures[kSky] && textures[kGlobe];
        if (own_sky) {
            for (int column = -2; column <= 2; ++column) add(float(column) * 2.6f - .25f * drift, 0, 1.3f, 0, grey(set.sky_brightness));
            show(textures[kSky], {.glow = true});
        }
        for (int column = -2; column <= 2 && !own_sky; ++column)
            for (int row = -1; row <= 1; ++row) add(float(column) * 2.4f - .25f * drift, float(row) * 1.2f, .6f, 0, grey(set.sky_brightness), 2);
        if (!own_sky) {
        show(textures[kStars], {.glow = true});
        add(-.5f - .1f * drift, .1f, 2.4f, .2f * drift, ~0u);
        show(textures[kBlueGas], {.glow = true});
        add(-.9f - .15f * drift, -.5f, 1.5f, -.3f * drift, color({1, 1, 1}, .55f));
        show(textures[kRedGas], {.glow = true});
        }

        const float radius = std::lerp(.42f, .6f, smooth(drift)) * course().planet_radius, x = .62f, y = .12f;
        constexpr float kInPicture = .31f;  // the planet's radius in it, the width is 1
        const float shake = .012f * power_at(t) * (float(time_ % 4) - 1.5f);
        if (own_sky) {  // a disc out of the picture, and the haze around it
            constexpr int kSides = 64;
            const auto on = [&](int side, float reach) {
                const float angle = float(side) * 6.2831853f / kSides, c = std::cos(angle), s = std::sin(angle);
                return std::pair{place(x + shake + c * radius * reach, y - shake + s * radius * reach), std::pair{.5f + .5f * c, .5f - .5f * s}};
            };
            const uint32_t light = grey(set.planet_brightness), haze = color({.612f, .713f, .85f}, .8f), none = color({.612f, .713f, .85f}, 0);
            for (int i = 0; i < kSides; i += 2) {
                corners.push_back({place(x + shake, y - shake), light, .5f, .5f});
                for (int k = 0; k < 3; ++k) {
                    const auto [at, uv] = on(i + k, 1);
                    corners.push_back({at, light, uv.first, uv.second});
                }
            }
            show(textures[kGlobe], {});
            for (const auto [from, to, inner, outer] : {std::tuple{.94f, 1.f, none, haze}, std::tuple{1.f, 1.12f, haze, none}})
                for (int i = 0; i < kSides; ++i) corners.insert(corners.end(), {{on(i, from).first, inner}, {on(i + 1, from).first, inner}, {on(i + 1, to).first, outer}, {on(i, to).first, outer}});
            show(0, {.solid = true});
        } else {
            add(x + shake, y - shake, .5f * radius / kInPicture, 0, grey(set.planet_brightness));
            show(textures[kPlanet], {});
            add(x + shake, y - shake, .5f * radius / kInPicture, .5f * drift, color({1, 1, 1}, .8f));
            show(textures[kClouds], {.glow = true});
        }

        // The beam flies from beside the eye to the planet.
        const float hit_x = x - .25f * radius, hit_y = y - .1f * radius;
        if (beam_) {
            const Vec from = place(-1.3f * wide, -1.5f, 1.2f), to = place(hit_x, hit_y, 12);
            const float reach = smooth(clamp01(t / std::max(1.f, impact()))), gone = clamp01((t - 230) / 30);
            const Vec along = to - from;
            const float thick = tall * (.95f + .1f * std::sin(t * 1.9f)) * (1 - gone);
            float width = 1;
            uint32_t tint = ~0u;
            const auto rib = [&](float at, float u, size_t side) {
                const Vec middle = from + along * at, half = normalized(cross(along, camera.eye - middle)) * (side ? thick : -thick) * width;
                corners.push_back({middle + half, tint, u, float(side)});
            };
            constexpr int kParts = 24;
            const float tip = std::max(0.f, reach - .08f);
            // A white one in a wider one of the attack's colour.
            for (const bool core : {false, true}) {
                width = core ? .7f : 1.7f, tint = core ? ~0u : color(tint_, 1);
                for (int i = 0; i < kParts; ++i) {
                    const float a = tip * float(i) / kParts, b = tip * float(i + 1) / kParts;
                    rib(a, 0, 0), rib(b, 1, 0), rib(b, 1, 1), rib(a, 0, 1);
                }
                if (gone < 1) show(textures[kBeam], {.glow = true});
                rib(tip, 1, 0), rib(reach, 0, 0), rib(reach, 0, 1), rib(tip, 1, 1);
                if (gone < 1) show(textures[kBeamTip], {.glow = true});
            }
        }

        if (const float power = power_at(t); power > 0) {
            const float since = t - impact();
            for (int i = 0; i < 6; ++i) {
                const float age = (since - float(i) * 38) / 55;
                if (age > 0 && age < 1) add(hit_x, hit_y, .1f + 2.2f * age, float(i), color({1, 1, 1}, .8f * (1 - age)));
            }
            show(textures[kWave], {.glow = true});
            for (int i = 0; i < 3; ++i) add(hit_x, hit_y, radius * (.35f + .3f * float(i)) * (.6f + .6f * power), float((time_ / 3 * 7 + i * 5) % 13), color(tint_ * .5f + Vec{.5f, .5f, .5f}, .9f));
            show(textures[kLightning], {.glow = true});
            // 4 x 4 pictures of flying sparks.
            const int frame = int(since / 3) % 16;
            add(hit_x, hit_y, .5f + .5f * power, 0, ~0u);
            for (auto& corner : corners) corner.u = (corner.u + float(frame % 4)) / 4, corner.v = (corner.v + float(frame / 4)) / 4;
            show(textures[kSparks], {.glow = true});
            const float size = (.25f + .75f * power) * course().impact_size + 3 * smooth((t - 215) / 70) + .03f * std::sin(t * 1.7f);
            add(hit_x, hit_y, size * 1.7f, 0, color(tint_, 1)), add(hit_x, hit_y, size, 0, ~0u);
            show(textures[kFlash], {.glow = true});
        }
        return flash();
    }

private:
    static constexpr uint32_t kSpeed = 0xA04;
    enum class Phase { kNone, kNot, kWaits, kScene, kEnds, kFades };  // kNot: this ultimate goes on as usual

    uint32_t battle_ = 0, attacker_ = 0;
    Phase phase_ = Phase::kNone;
    int time_ = 0;  // in the phase; kEnds goes on from kScene
    float speeds_[2] = {1, 1};
    bool beam_ = true;
    float cut_ = 0;
    std::pair<uint32_t, uint32_t> sound_;  // bank and number
    Vec tint_;
    uint32_t character_ = 0;  // whose attack it is
    struct Playing {
        const mods::Features::Sound* sound;
        size_t at;
    };
    std::vector<Playing> playing_;

    const mods::Features::Course& course() const { return beam_ ? GetFeatures().beam : GetFeatures().explosion; }

    void play() {
        static OwnSound out;
        if (playing_.empty()) return;
        out.feed([&] {
            std::array<float, 2> all{};
            for (auto& [sound, at] : playing_)
                if (at < sound->samples.size()) all[0] += sound->samples[at][0] * sound->volume * .36f, all[1] += sound->samples[at][1] * sound->volume * .36f, ++at;
            return all;
        });
        std::erase_if(playing_, [](const Playing& one) { return one.at >= one.sound->samples.size(); });
    }

    float impact() const { return course().impact_start; }
    float power_at(float t) const { return clamp01((t - impact()) / course().impact_frames); }

    void set_speeds(const Memory& memory, float factor) const {
        for (uint32_t player = 0; player < 2; ++player) set_float(memory, fighter(memory, player) + kSpeed, speeds_[player] * factor);
    }

    // Whether this ultimate gets the scene, and which: one with blows does not, one that explodes has no beam.
    bool wanted(const Memory& memory) {
        const uint32_t at = fighter(memory, attacker_), fight = memory.get(battle_ + 0x3C), victim = 1 - attacker_;
        const uint32_t kind = memory.get(at + 0xD48), member = memory.get(memory.get(fight + 0x487C + victim * 4) + 0x1C);
        if (memory.get(at + 0xD40) != 4 || !kind || member > 4) return false;
        const uint8_t type = memory.base[kind], part = memory.base[kind + 1];
        const auto& set = GetFeatures();
        const bool rush = (type == 4 && part != 11) || type == 10;
        beam_ = rush ? set.rush == mods::Features::Rush::kBeam : type != 4;
        const auto at_first = [&] { cut_ = course().freeze_at, tint_ = {course().impact_color[0], course().impact_color[1], course().impact_color[2]}; };
        at_first();
        uint32_t character = memory.get(at + 0x24);
        if (const auto* added = GetAddedCharacters())
            if (const auto form = std::ranges::find(added->forms(), character, &mods::AddedForm::id); form != added->forms().end()) character = form->attacks;
        character_ = character;
        for (const Ultimate& known : kUltimates)
            if (known.character == character && known.attack == memory.get(at + 0xD44)) beam_ = known.beam, at_first(), tint_ = known.tint, cut_ = known.cut ? known.cut : cut_;
        const auto in = [&](const std::vector<mods::Features::Attack>& list) {
            const auto found = std::ranges::find_if(list, [&](const auto& own) { return own.character == character && own.attack == memory.get(at + 0xD44); });
            return found == list.end() ? nullptr : &*found;
        };
        if (in(set.without)) return false;
        const auto* const own_explosion = in(set.explosions);
        const auto* const own = own_explosion ? own_explosion : in(set.beams);
        if (own) beam_ = !own_explosion, cut_ = own->cut ? own->cut : course().freeze_at;
        else if (rush && set.rush == mods::Features::Rush::kOff) return false;
        for (const auto& own : GetFeatures().tints)
            if (own.character == character && own.attack == memory.get(at + 0xD44)) tint_ = {own.color[0], own.color[1], own.color[2]};
        const uint32_t health = fight + victim * 0xB85C + member * 0x24DC + 0x4924;
        return float(int32_t(memory.get(health + 0x2C))) < GetFeatures().hp_percent / 100 * float(int32_t(memory.get(health + 0x28)));
    }
} scene;

}  // namespace

void PlayEffect(PPCContext& __restrict ctx, uint8_t* base) {
    scene.remember(ctx.r4.u32, ctx.r5.u32);
    // A mod may lack a bank of sounds; the game would read from nothing.
    if (ctx.r4.u32 < 39 && !Memory{base}.get(ctx.r3.u32 + 16 + ctx.r4.u32 * 4)) return void(ctx.r3.s64 = -1);
    play_effect.game(ctx, base);
}
void LendPlanetMemory(bool lend) {
    if (std::exchange(lent, lend) || !lend) return;
    auto* const heap = rex::kernel::ThreadState::Get()->GetAddressSpace();
    for (Texture& texture : made)
        if (const Texture gone = std::exchange(texture, {}); gone.at) heap->SystemHeapFree(gone.pixels), heap->SystemHeapFree(gone.at);
    if (std::exchange(textures, {})[0]) done = false;  // else the disc does not have them
}
void PreparePlanetDestruction(uint8_t* base) {
    if (PlanetDestruction()) ready(base);
}
void TickPlanetDestruction(PPCContext& ctx, uint8_t* base) { scene.tick(ctx, base); }
bool DrawPlanetDestruction(PPCContext& ctx, uint8_t* base, uint32_t list, const Camera& camera) { return scene.draw(ctx, base, list, camera); }
