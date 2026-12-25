// Auras that mods add: AuraCreator/<name>.json, the files of the original port's aura editor.
#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "character_folders.h"

namespace rb2::modloader {

// Numbers are factors with 1 for "normal" unless the default says otherwise. Names and defaults are the original's;
// it has about 25 more fields, mostly for effects over the whole screen, that this port does not draw.
struct Aura {
    enum class Shape { kStrokes, kSpikes, kTongues, kFire, kNone, kClassic };
    enum class Heart { kNone, kFlame, kCloud };
    using Color = std::array<float, 3>;
    // What Full and Raging change: a fighter with full power, and in Raging Soul.
    struct Power {
        float size, height, spikes, count, length, speed, pulse, glow, lightning;
    };

    std::string name;
    std::vector<uint32_t> characters;  // the mod's own numbers, or the base game's
    Shape shape = Shape::kNone;
    Heart heart = Heart::kCloud;
    Color edge{}, body{}, core{}, outline{1, .9f, .1f}, bolt{1, 1, 1}, bolt_glow{0, .47f, 1};
    // Below 0 stands for "not given": then the colours above take their place.
    Color inner_edge{-1, -1, -1}, inner_body{-1, -1, -1}, inner_light_color{-1, -1, -1}, ki_core{-1, -1, -1}, outer_near{1, 1, 1};
    float width = 1, height = 1, reach = 1, density = 1, opacity = 1, fill = .6f, edge_light = .6f, saturation = 1;
    float tips = 0, tip_count = 1, tip_variety = 1, ragged = 0, rise = 0, outline_size = 0;
    float speed = 2.5f, flicker = 1, pulse = 0, pulse_speed = 1, trail = 1, front = 0;
    float charge_spikes = 1, charge_count = 1, charge_length = 1, charge_size = 1, charge_speed = 1, charge_pulse = 1;
    float dash_spikes = 1, dash_count = 1, dash_length = 1, dash_size = 1, dash_speed = 1, dash_tail = 1;
    float off = .05f, low_aura = 0, low_size = .45f, mid_size = .76f, high_size = 1, calm_size = .46f, calm_light = .5f, move_size = .58f, stand_size = 1;
    Power full{1.04f, 1.06f, .55f, .9f, .8f, 1.35f, .6f, 1.25f, .5f}, raging{1.1f, 1.12f, 1, 1.2f, 1.1f, 1.75f, 1.2f, 1.5f, 1.2f};
    float outer_glow = 0, outer_glow_size = 1, glow = 1, ground_light = 1;
    float lightning = 0, bolt_size = 1, bolt_spread = 1, bolt_time = 1, sparks = .5f, motes = 1, mote_size = 1;
    float reach_with_ki = 0, inner_size = 1, inner_light = .45f, tip_curve = 1, tip_climb = 1, tip_break = .7f, whip = 0, whip_speed = 1, held = 0, contrast = 1, chaos = 1;
    float ki_height = 1, ki_waves = 1, ki_speed = 1, ki_opacity = 1, ki_light = 1, ki_edge_light = -1;  // only for kClassic
    float tears = 3, tear_size = 1, tear_rise = 1, tear_last = 1, tear_variety = 1, tear_large = .31f, tear_large_size = 1, bits = 0, bit_size = 1, bit_rise = 1, bit_last = 1;
    float dash_turn = 1, dash_tail_width = 1, dash_tail_heat = 1, stand_tail = 1, charge_tail = 1, low_outline = .3f, high_spikes = 0;
    float full_burst = 1.1f, raging_burst = 1.4f, blast_dome = 1, blast_flash = 1, blast_pillar = 1, blast_arcs = 1, blast_lines = 1, blast_size = 1;
    float ground_fade = 0, see_through = 0, smoke = 0, streams = 0, softness = 0, hot = .8f, glow_spread = 1, cloud_blur = 1, cloud_depth = 1;
    float outer_width = 1, outer_own = 0, bolt_twist = 1, bolt_light = 1;
    float haze = .22f;  // "SpeedBlur" of "game": what is left of the game's own light that rises from a strong fighter
};

// Looks in AuraCreator beside the game and in Modloader, and in the unpacked .rb2mod files. A later file wins for its characters.
std::vector<Aura> find_auras(const std::filesystem::path& modloader, std::vector<Diagnostic>& diagnostics);

}  // namespace rb2::modloader
