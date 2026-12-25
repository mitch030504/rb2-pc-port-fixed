#include "auras.h"

#include <array>

#include "mods.h"

namespace {

using rb2::modloader::Aura;
constexpr float kTick = 1 / 60.f, kTurn = 6.2831853f;

Hook model_of{0x82191310, nullptr};       // (side)
Hook place_of_bone{0x823C5A58, nullptr};  // (model, bone, result, 0)

// Always the same number between 0 and 1 for a number.
float hash(float n) {
    const float wave = std::sin(n * 127.1f + 11.7f) * 43758.5f;
    return wave - std::floor(wave);
}
float part_of(float value) { return value - std::floor(value); }
float ease(float from, float to, float seconds) { return from + (to - from) * (1 - std::exp(-kTick / seconds)); }

Vec tint(const Aura& look, const Aura::Color& color) {
    const Vec rgb{std::max(color[0], 0.f), std::max(color[1], 0.f), std::max(color[2], 0.f)};
    const float gray = rgb.x * .3f + rgb.y * .59f + rgb.z * .11f;
    const Vec result = Vec{gray, gray, gray} + (rgb - Vec{gray, gray, gray}) * look.saturation;
    return look.contrast == 1 ? result : result * look.contrast + Vec{.5f, .5f, .5f} * (1 - look.contrast);
}
bool given(const Aura::Color& color) { return color[0] >= 0; }
Vec mix(const Vec& a, const Vec& b, float t) { return a + (b - a) * t; }

// How each shape's flames are: how many on a side, how long in metres, how bent (1 is straight), how torn.
constexpr struct { float count, length, bend, torn; } kShapes[] = {{13, .5f, 1, 0}, {9, .85f, 1, 0}, {4, .75f, 1.8f, 0}, {8, .42f, 1.3f, .35f}, {3, .12f, 2, 0}, {6, .55f, 1.5f, 0}};

// The numbers for sizes and times come from the original port where its code shows them; the shape is this port's own,
// because the original draws it with programs for the graphics card that exist only compiled.
class FighterAura {
public:
    void tick(PPCContext& ctx, uint8_t* base, uint32_t player, std::optional<Ground> ground) {
        const Memory memory{base};
        const uint32_t at = fighter(memory, player);
        const Aura* const look = at ? look_of(memory.get(at + 0x24)) : nullptr;
        if (look != look_ || at != at_) *this = FighterAura(look, at);
        if (!look_) return;
        const uint32_t part = memory.get(battle(memory) + 0x3C), display = memory.get(part + 0x487C + player * 4);
        const uint32_t member = display ? std::min(memory.get(display + 0x1C), 4u) : 0;
        const float ki = clamp01(get_float(memory, part + 0x4924 + player * 0xB85C + member * 0x24DC + 0x34) / 200);
        const uint32_t state = memory.get(at + 0xB90), step = memory.get(at + 0x9BC), power = std::min(memory.get(at + 0x1450), 2u);
        const bool charging = state == 0x37, dashing = (state - 0x38 < 6 && step < 3) || (state == 0x43 && step < 2);

        const Vec now = get_vec(memory, at + 0x30), way = seen_ ? now - place_ : Vec{};
        place_ = now, seen_ = true, ground_ = ground;
        if (length(way) > .04f && length(way) < 3) way_ = normalized(mix(way_, normalized(way), .25f));

        const bool strong = charging || dashing || power;
        const float shown = state < 0x96 && (strong || ki >= look_->off);
        shown_ = ease(shown_, shown, .12f);
        // With little ki only a thin outline is left of the aura.
        low_ = ease(low_, strong ? 1 : 1 - (1 - clamp01(look_->low_aura)) * smooth((look_->off + .27f - ki) / .18f), .12f);
        // Full power and Raging Soul begin with a burst.
        if (power != power_ && power) blast_ = power == 1 ? look_->full_burst : look_->raging_burst, blast_age_ = 0;
        power_ = power;
        blast_age_ += kTick;
        ki_ = ease(ki_, charging || power ? 1 : dashing ? std::max(ki, .85f) : ki, .2f);
        charge_ = ease(charge_, charging, .1f), dash_ = ease(dash_, dashing, .1f);
        full_ = ease(full_, power == 1, .2f), raging_ = ease(raging_, power == 2, .2f);
        const float faster = 1 + (look_->full.speed - 1) * full_ + (look_->raging.speed - 1) * raging_;
        rise_ += (.62f + .75f * ki_) * look_->speed * look_->tip_climb * (classic() ? look_->ki_speed : 1) * faster * (1 + .5f * charge_ * look_->charge_speed + .8f * dash_ * look_->dash_speed) * kTick;
        beat_ += look_->pulse_speed * kTick;
        time_ += kTick;
        // Drawn by hand the flames would keep each picture for some time.
        if (++ticks_ >= look_->held) ticks_ = 0, held_rise_ = rise_, held_time_ = time_;
        // The game's own aura is in these places of the fighter's list of effects; the bit keeps an effect from being drawn.
        hide(memory, 0x1E | (charging ? 0x18000 : 0), shown > 0);
    }

    float haze() const { return look_ ? std::lerp(1.f, look_->haze, shown_) : 1; }

    void draw(PPCContext& ctx, uint8_t* base, uint32_t list, const Camera& camera, uint32_t player) const {
        const Memory memory{base};
        if (!look_ || shown_ < .02f || fighter(memory, player) != at_) return;
        if (memory.get(at_ + 0x145C) & 0x40000) return;  // the game does not draw this fighter's effects now, either
        const Vec hips = bone(ctx, base, player, 2), head = bone(ctx, base, player, 7);
        if (!camera.sees(hips, 3)) return;
        const Aura& look = *look_;
        const float rise_ = held_rise_, time_ = held_time_;  // these are the ones to draw with
        const float strong = std::max(charge_, dash_), power = clamp01(full_ + raging_), wild = look.chaos * raging_;
        const bool ki_look = classic();
        const auto powered = [&](float Aura::Power::* what) { return 1 + (look.full.*what - 1) * full_ + (look.raging.*what - 1) * raging_; };
        const float by_ki = ki_ < .5f ? std::lerp(look.low_size, look.mid_size, ki_ * 2) : std::lerp(look.mid_size, look.high_size, ki_ * 2 - 1);
        const float beat = 1 + .06f * (look.pulse + look.charge_pulse * charge_ + (powered(&Aura::Power::pulse) - 1) * power) * std::sin(beat_ * 9);
        const float size = std::lerp(std::lerp(look.calm_size, look.move_size, strong), 1.f, std::max(power, charge_)) * by_ki * powered(&Aura::Power::size) * beat *
                           look.stand_size * std::lerp(std::lerp(1.f, look.charge_size, charge_), look.dash_size, dash_);
        const float light = std::lerp(std::lerp(look.calm_light, look.calm_light * .5f + .5f, strong), 1.f, power);
        const float alpha = shown_ * look.opacity * (ki_look ? look.ki_opacity : 1) * (1 - .08f * (look.flicker + wild) * hash(std::floor(time_ * 30)));

        // The flames lie in a plane that turns with the camera, and point up or away from where the fighter flies to.
        // Seen from their end the plane leans over, so that there is something to see.
        const Vec to_eye = normalized(camera.eye - hips), wanted = normalized(mix({0, 1, 0}, way_ * -1, clamp01(dash_ * look.dash_turn)));
        const float seen_from_side = length(cross(wanted, to_eye)), lean = smooth((.75f - seen_from_side) / .4f);
        const Vec flat = seen_from_side > .05f ? (wanted - to_eye * dot(wanted, to_eye)) * (1 / seen_from_side) : normalized(cross(to_eye, {to_eye.z, 0, -to_eye.x}));
        const Vec up = normalized(mix(wanted, flat, lean)), side = normalized(cross(up, to_eye));
        const float body = std::clamp(length(head - hips), .4f, 1.2f) / .62f;  // 1 for a grown fighter
        const float tall = (1.35f + 1.35f * size) * body * look.height * powered(&Aura::Power::height) * (1 + .6f * dash_ * look.dash_tail * look.trail) * (ki_look ? look.ki_height : 1) *
                           std::max((look.charge_tail - 1) * charge_ * (1 - dash_) + (look.stand_tail - 1) * (1 - strong) + 1, .1f) * std::max(seen_from_side, .45f);
        const float wide = (.36f + .42f * size) * body * look.width * std::lerp(1.f, look.dash_tail_width, dash_);
        Vec foot = hips - up * (1.02f * body);
        if (ground_) foot.y = std::max(foot.y, ground_->point.y + .02f);

        const auto& kind = kShapes[size_t(look.shape)];
        const float more = std::lerp(std::lerp(1.f, 1 + .4f * look.charge_count, charge_), 1 + .3f * look.dash_count, dash_) * powered(&Aura::Power::count);
        const float longer = std::lerp(std::lerp(1.f, 1 + .5f * look.charge_length * look.charge_spikes, charge_), 1 + .7f * look.dash_length * look.dash_spikes, dash_);
        const float count = std::clamp(kind.count * look.tip_count * (ki_look ? look.ki_waves : 1) * more, 1.f, 20.f);
        const float flame = (kind.length + .3f * look.tips) * look.reach * (1 + look.reach_with_ki * ki_ + look.high_spikes * smooth((ki_ - .6f) / .4f)) * longer * (.45f + .55f * size) * body * (1 + (powered(&Aura::Power::length) - 1 + .3f * (powered(&Aura::Power::spikes) - 1)) * power);

        const float edge_light = ki_look && look.ki_edge_light >= 0 ? look.ki_edge_light : look.edge_light;
        const Vec edge = tint(look, look.edge) * (.7f + .5f * edge_light), middle = tint(look, look.body);
        const Vec core = mix(middle, tint(look, ki_look && given(look.ki_core) ? look.ki_core : look.core), clamp01(look.hot * 1.25f * std::lerp(1.f, look.dash_tail_heat, dash_)));
        const Vec inner_edge = given(look.inner_edge) ? tint(look, look.inner_edge) : middle, inner_body = given(look.inner_body) ? tint(look, look.inner_body) : core;
        const float glow = look.glow * (ki_look ? look.ki_light : 1) * light * powered(&Aura::Power::glow);
        const auto flames = [&](const Vec& at, float strength) {
            struct Band { float out; Vec rgb; float alpha; };
            const Vec rim = mix(middle, look.outline_size > 0 ? tint(look, look.outline) : edge, low_);
            const float thick = .06f + .05f * std::lerp(look.low_outline, look.outline_size, low_), filled = std::min(.25f + .75f * look.fill, 1.f) * low_;
            const float inside = .9f * filled * (1 - .85f * clamp01(look.see_through)), rim_alpha = .95f * std::lerp(clamp01(look.low_outline * 2), 1.f, low_), soft = .25f * std::min(look.softness, 2.f);
            const std::array<Band, 6> bands{{{0, core, inside}, {.4f, core, inside}, {.72f - soft * .3f, middle, filled}, {1 - thick - soft * .5f, middle, filled}, {1 - thick * .4f, rim, rim_alpha * (1 - soft)}, {1.05f + soft, rim, 0}}};
            const float bend = kind.bend * look.tip_curve, variety = clamp01(look.tip_variety + .4f * wild), torn = kind.torn + .4f * look.ragged + .12f * wild + .15f * (look.tip_break - .7f);
            const float fade_in = .06f + (ground_ ? .3f * std::min(look.ground_fade, 2.f) : 0);
            constexpr int kSteps = 88;
            std::vector<Corner> corners;
            corners.reserve(2 * kSteps * (bands.size() - 1) * 4);
            for (const float left : {-1.f, 1.f}) {
                std::array<std::array<Corner, bands.size()>, kSteps + 1> line;
                for (int i = 0; i <= kSteps; ++i) {
                    const float t = float(i) / kSteps, along = t * count - rise_ * (1 + .6f * look.rise) + (left > 0 ? .43f : 0);
                    // Each flame grows, ends in a point and falls back. A second row stands between those of the first.
                    float tip = 0;
                    for (const float row : {0.f, 1.f}) {
                        const float which = std::floor(along + row * .5f), f = along + row * .5f - which;
                        const float grown = f < .72f ? std::pow(smooth(f / .72f), bend) : 1 - smooth((f - .72f) / .28f);
                        tip = std::max(tip, grown * std::lerp(1.f, .45f + .9f * hash(which + left * 17 + row * 41), variety) * (1 - .3f * row));
                    }
                    tip += torn * (noise(along * 5 + left * 31, rise_ * 2) - .5f);
                    tip *= flame * smooth(t / .12f) * (1 - .35f * t);
                    const float half = wide * 1.87f * std::pow(t, .35f) * std::pow(1 - t, .6f) * (1 + .1f * std::sin(t * 7 - rise_ * 3 + left));
                    const float swing = .25f * look.whip * wide * t * std::sin(t * 5 - time_ * 7 * look.whip_speed);
                    for (size_t b = 0; b < bands.size(); ++b) {
                        const float out = bands[b].out, outer = out * out;
                        const Vec p = at + up * (tall * t + tip * outer * 1.25f) + side * (left * (half * out + tip * outer * .42f) + swing);
                        const float fade = smooth(t / fade_in) * (1 - .25f * t);
                        line[i][b] = {p, color(bands[b].rgb * (.75f + .35f * glow), bands[b].alpha * fade * strength * alpha * (.7f + .3f * light))};
                    }
                }
                for (int i = 0; i < kSteps; ++i)
                    for (size_t b = 0; b + 1 < bands.size(); ++b) corners.insert(corners.end(), {line[i][b], line[i][b + 1], line[i + 1][b + 1], line[i + 1][b]});
            }
            ::draw(ctx, base, list, 0, corners);
        };

        static const uint32_t puff = make_texture(base, [](float x, float y) {
            const float inside = std::max(0.f, 1 - x * x - y * y);
            return color({1, 1, 1}, inside * inside * (.55f + .6f * noise(x * 2.3f + 9, y * 2.3f + 9)));
        });
        static const uint32_t spot = make_texture(base, [](float x, float y) { return color({1, 1, 1}, std::pow(std::max(0.f, 1 - x * x - y * y), 2.f)); });
        if (!puff || !spot) return;
        const Vec behind = normalized(Vec{to_eye.x, 0, to_eye.z}) * -.45f;
        std::vector<Corner> lights, clouds;
        // Light round the whole aura and on the ground.
        const Vec center = foot + up * (tall * .42f) + behind;
        const float halo = (.16f * glow + .3f * look.outer_glow) * low_, spread = look.outer_glow_size * (.5f + .5f * look.glow_spread);
        add_square(lights, center, side * (wide * 2.3f * spread * look.outer_width), up * (tall * .8f * spread), color(look.outer_own > 0 ? tint(look, look.outer_near) : edge, halo * alpha));
        if (ki_look) add_square(lights, hips, side * (wide * 1.2f), up * (wide * 1.6f), color(given(look.inner_light_color) ? tint(look, look.inner_light_color) : mix(middle, {1, 1, 1}, .22f), .5f * look.inner_light * low_ * alpha));
        if (ground_ && look.ground_light > 0) {
            const float nearness = 1 - clamp01((hips.y - ground_->point.y - .9f) / 1.5f), wide_light = wide * 2.2f;
            const Vec one = normalized(cross(ground_->normal, {0, 0, 1})) * wide_light, other = normalized(cross(one, ground_->normal)) * wide_light;
            add_square(lights, {hips.x, ground_->point.y, hips.z}, one, other, color(edge, .4f * nearness * look.ground_light * light * low_ * alpha));
            // Nearer to the eye, at the same place on the screen: the ground is not quite flat and would cut into it.
            for (auto corner = lights.end() - 4; corner != lights.end(); ++corner) corner->at = mix(corner->at, camera.eye, .06f);
        }
        if (look.heart != Aura::Heart::kNone) {
            const bool cloud = look.heart == Aura::Heart::kCloud;
            const int puffs = cloud ? 14 : 9;
            for (int i = 0; i < puffs; ++i) {
                const float all = rise_ * .32f + float(i) / puffs, life = part_of(all), seed = std::floor(all) * 7 + i;
                const float across = (hash(seed) * 2 - 1) * wide * .75f * look.inner_size * (1 - .5f * life), big = wide * (cloud ? .75f * (.5f + .5f * look.cloud_blur) : .45f) * look.inner_size * (.7f + .6f * hash(seed + .3f)) * (1 - .4f * life);
                const float turn = hash(seed + .6f) * kTurn + life, c = std::cos(turn) * big, s = std::sin(turn) * big;
                add_square(clouds, foot + behind * (cloud ? look.cloud_depth : 1) + up * (tall * (.08f + .8f * life)) + side * across, side * c + up * s, up * (c * (cloud ? 1 : 1.8f)) - side * s,
                           color(mix(inner_body, inner_edge, life), .34f * look.density * look.fill * low_ * alpha * light * std::sin(life * kTurn / 2)));
            }
        }
        // Pieces that break off the flames, and smoke.
        const auto pieces = [&](float amount, float large, float large_size, float variety, float big, float speed, float last, const Vec& rgb, float bright, float first) {
            for (int i = 0, n = int(std::min(amount, 40.f)); i < n; ++i) {
                const float all = rise_ * .45f / std::max(last, .1f) + hash(first + i), life = part_of(all), seed = first + i * 3 + std::floor(all) * 13;
                const float size = big * (hash(seed + .7f) < large ? 1.6f * large_size : 1.f) * std::lerp(1.f, .6f + .8f * hash(seed + .4f), clamp01(variety)) * (1 - .6f * life);
                const Vec p = foot + behind + up * (tall * (.55f + (.35f + .6f * hash(seed + .2f)) * speed * life)) + side * ((hash(seed) * 2 - 1) * wide * (1 + .3f * life));
                add_square(clouds, p, side * size, up * (size * 1.9f), color(rgb, bright * std::sin(life * kTurn / 2) * low_ * alpha));
            }
        };
        pieces(look.tears * (1 + power), look.tear_large, look.tear_large_size, look.tear_variety, .09f * look.tear_size, look.tear_rise, look.tear_last, edge, .7f, 500);
        pieces(10 * look.bits, 0, 1, 1, .035f * look.bit_size, 1.3f * look.bit_rise, look.bit_last, edge, .9f, 700);
        pieces(8 * look.smoke, .5f, 1, 1, .35f, 1.2f, 1.6f, {.35f, .35f, .37f}, .35f, 900);
        // Small lights that rise, and short bright sparks.
        const auto particles = [&](float amount, float speed, float big, float bright, const Vec& rgb, float first) {
            for (int i = 0, n = int(std::min(amount, 60.f)); i < n; ++i) {
                const float all = time_ * speed * (.7f + .6f * hash(first + i)) + hash(first + i + .5f), life = part_of(all), seed = first + i + std::floor(all) * 13;
                const float angle = hash(seed) * kTurn, out = wide * (.5f + .9f * hash(seed + .2f));
                const Vec p = hips + Vec{std::cos(angle) * out, 0, std::sin(angle) * out} + up * (tall * (life * .8f - .35f)), forward = normalized(camera.eye - p);
                const Vec one = normalized(cross(up, forward)) * big, other = cross(forward, one) * (big > .02f ? 1.f : big > .01f ? 3.f : 14.f);
                add_square(lights, p, one, other, color(rgb, bright * std::sin(life * kTurn / 2) * low_ * alpha));
            }
        };
        particles(12 * look.streams, 1.4f, .009f, .7f, mix(edge, {1, 1, 1}, .3f), 200);
        particles(10 * look.motes * (.4f + .6f * std::max(strong, power)), .8f, .035f * look.mote_size, .9f, mix(edge, {1, 1, 1}, .35f), 100);
        particles(18 * look.sparks * std::max(strong, power), 2.2f, .012f, 1, {1, 1, 1}, 300);

        // The burst of full power: a light, a dome, a pillar and lines that fly apart, for a good half second.
        const float blast = blast_age_ < .6f ? std::exp(-7 * blast_age_) * std::min(blast_, 1.6f) : 0, blast_size = std::max((.4f * blast_ + .6f) * look.blast_size, .1f), grown = 1 + 6 * blast_age_;
        if (blast > .01f) {
            const Vec middle_of = foot + up * (.9f * body);
            add_square(lights, middle_of, side * (1.6f * blast_size), up * (1.6f * blast_size), color(mix(edge, {1, 1, 1}, .6f), blast * look.blast_flash * alpha));
            add_square(lights, middle_of, side * (blast_size * grown), up * (blast_size * grown), color(edge, .7f * blast * look.blast_dome * alpha));
            add_square(lights, middle_of + up * (1.5f * blast_size), side * (.35f * blast_size), up * (3.5f * blast_size), color(mix(edge, {1, 1, 1}, .4f), blast * look.blast_pillar * alpha));
            for (int i = 0; i < 18; ++i) {
                const float angle = (i + hash(i + 40.f)) * kTurn / 18;
                const Vec away = side * std::cos(angle) + up * std::sin(angle), across = cross(away, to_eye) * (.012f * blast_size);
                add_square(lights, middle_of + away * (blast_size * grown * (.7f + .5f * hash(i + 60.f))), across, away * (.45f * blast_size), color(mix(edge, {1, 1, 1}, .5f), blast * look.blast_lines * alpha));
            }
        }

        ::draw(ctx, base, list, spot, lights, {.glow = true});
        ::draw(ctx, base, list, puff, clouds);
        if (look.shape != Aura::Shape::kNone) {
            flames(foot + behind, 1);
            if (look.front > 0) flames(foot + to_eye * .35f, .35f * std::min(look.front, 1.5f));
        }
        draw_bolts(ctx, base, list, camera, foot, up, side, tall, wide, alpha, look.lightning * low_ + look.full.lightning * full_ + look.raging.lightning * raging_ + 2 * blast * look.blast_arcs);
    }

private:
    FighterAura(const Aura* look, uint32_t at) : look_(look), at_(at) {}
public:
    FighterAura() = default;

private:
    bool classic() const { return look_->shape == Aura::Shape::kClassic; }

    static const Aura* look_of(uint32_t character) {
        const auto& all = GetAuras();
        if (all.empty()) return nullptr;
        if (const auto* const added = GetAddedCharacters())
            for (const auto& form : added->forms())
                if (form.id == character && form.form) character = form.form->number;
        for (auto aura = all.rbegin(); aura != all.rend(); ++aura)
            if (std::ranges::contains(aura->characters, character)) return &*aura;
        return nullptr;
    }

    static Vec bone(PPCContext& ctx, uint8_t* base, uint32_t player, uint32_t number) {
        const Memory memory{base};
        PPCContext own = ctx;
        own.r1.u64 -= 768;  // room on the game's stack
        const uint32_t place = own.r1.u32 + 256, model = call(model_of, own, base, {player});
        if (!model) return get_vec(memory, fighter(memory, player) + 0x30) + Vec{0, number == 2 ? .1f : .75f, 0};
        call(place_of_bone, own, base, {model, number, place, 0});
        return get_vec(memory, place);
    }

    void hide(const Memory& memory, uint32_t places, bool hidden) {
        const uint32_t effects = memory.get(0x8264C37C) ? memory.get(memory.get(0x8264C37C)) : 0;
        if (!effects || (!hidden && !hides_)) return;
        for (uint32_t i = 0; i < 20; ++i) {
            const uint32_t number = memory.get(at_ + 0xA48 + i * 4), flags = effects + number * 0x710 + 0x2C4;
            if (places >> i & 1 && number < 128) memory.set(flags, (memory.get(flags) & ~0x10u) | (hidden ? 0x10 : 0));
        }
        hides_ = hidden;
    }

    void draw_bolts(PPCContext& ctx, uint8_t* base, uint32_t list, const Camera& camera, const Vec& foot, const Vec& up, const Vec& side, float tall, float wide, float alpha, float amount) const {
        if (amount <= 0) return;
        const Aura& look = *look_;
        const float seconds = .11f * std::max(look.bolt_time, .1f), when = std::floor(time_ / seconds), age = part_of(time_ / seconds);
        std::vector<Corner> corners;
        for (int i = 0; i < 5; ++i) {
            const float seed = when * 19 + i * 101;
            if (hash(seed) > amount * .4f) continue;
            constexpr int kParts = 14;
            // From one side of the body to the other.
            const float left = hash(seed + 3) < .5f ? -1.f : 1.f, reach = wide * look.bolt_spread, low = .05f + .35f * hash(seed + 1), high = low + .2f + .4f * hash(seed + 2), depth = hash(seed + 4) - .3f;
            const Vec out = cross(side, up), start = foot + up * (tall * low) + side * (left * reach) + out * depth, end = foot + up * (tall * high) - side * (left * .7f * reach) + out * depth;
            Vec before = start;
            for (int k = 1; k <= kParts; ++k) {
                const float t = float(k) / kParts, wild = std::sin(t * kTurn / 2) * .13f * look.bolt_spread * look.bolt_twist;
                const Vec next = mix(start, end, t) + side * ((hash(seed + k * 3.1f) * 2 - 1) * wild) + up * ((hash(seed + k * 5.3f) * 2 - 1) * wild);
                const Vec across_line = normalized(cross(next - before, camera.eye - next));
                for (const auto& [thick, rgb, bright] : {std::tuple{.06f, tint(look, look.bolt_glow), .4f * look.bolt_light}, {.007f, tint(look, look.bolt), 1.f}}) {
                    const Vec half = across_line * (thick * look.bolt_size);
                    const uint32_t bolt = color(rgb, bright * (1 - age * .6f) * alpha), out = color(rgb, thick > .02f ? 0 : bright * alpha);
                    corners.insert(corners.end(), {{before, bolt}, {next, bolt}, {next + half, out}, {before + half, out}, {before, bolt}, {next, bolt}, {next - half, out}, {before - half, out}});
                }
                before = next;
            }
        }
        ::draw(ctx, base, list, 0, corners, {.glow = true});
    }

    const Aura* look_ = nullptr;
    uint32_t at_ = 0;
    bool seen_ = false, hides_ = false;
    Vec place_, way_{0, -1, 0};
    std::optional<Ground> ground_;
    float shown_ = 0, ki_ = 0, charge_ = 0, dash_ = 0, full_ = 0, raging_ = 0, rise_ = 0, beat_ = 0, time_ = 0, low_ = 1, held_rise_ = 0, held_time_ = 0, blast_ = 0, blast_age_ = 9;
    uint32_t power_ = 0, ticks_ = 0;
};
std::array<FighterAura, 2> auras;

// The end of a picture: light and blur over the whole of it.
extern Hook finish_picture;
void FinishPicture(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t blur = memory.get(ctx.r3.u32 + 0xAC), values = blur && memory.get(blur + 4) ? memory.get(blur + 0x2C) : 0;
    const float left = battle(memory) ? std::min(auras[0].haze(), auras[1].haze()) : 1;
    if (!values || left >= 1) return finish_picture.game(ctx, base);
    const float before = get_float(memory, values + 0x2C);
    set_float(memory, values + 0x2C, before * left);
    finish_picture.game(ctx, base);
    set_float(memory, values + 0x2C, before);
}
Hook finish_picture{0x82166DC0, FinishPicture};

Hook* const all[] = {&model_of, &place_of_bone, &finish_picture};

}  // namespace

void AuraTick(PPCContext& ctx, uint8_t* base, uint32_t player, std::optional<Ground> ground) { auras[player].tick(ctx, base, player, ground); }
void DrawAura(PPCContext& ctx, uint8_t* base, uint32_t list, const Camera& camera, uint32_t player) { auras[player].draw(ctx, base, list, camera, player); }
std::span<Hook* const> AuraHooks() { return all; }
