// The looks of Raging Rain and Planet Destruction that a mod can change: Features/<name>/<name>.ini, as in the original port.
#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <vector>

#include "character_folders.h"

namespace rb2::modloader {

struct Features {
    float rise_seconds = 2.5f, fall_seconds = 3, speed = 24, density = 1, brightness = 1, splashes = 1, splash_size = .09f, volume = .18f;
    std::array<float, 2> wind{5, 2};
    std::array<float, 4> color{.75f, .82f, .92f, .35f}, splash_color{.78f, .85f, .95f, .55f};
    std::vector<std::array<float, 2>> sound;  // rain.wav, 48,000 left and right a second

    struct Tint {
        uint32_t character, attack;
        std::array<float, 3> color;
    };
    struct Attack {
        uint32_t character, attack;
        float cut = 0;  // percent of its film, 0 as for the others
    };
    struct Sound {
        std::vector<std::array<float, 2>> samples;
        int tick;
        float volume;
    };
    struct Course {  // of an attack with a beam, or one that explodes. The sizes are parts of the usual ones.
        float freeze_at, impact_start, impact_frames = 180, impact_size = 1, planet_radius = 1;
        std::array<float, 3> impact_color{1, .55f, .2f};
        std::vector<Sound> sounds;
    };
    float hp_percent = 45, resume_speed = 4, flash_frames = 24, sky_brightness = 1, planet_brightness = 1;
    Course beam{58, 55}, explosion{62, 20};
    std::vector<Attack> beams, explosions, without;  // go before the usual ones
    enum class Rush { kOff, kBeam, kExplosion } rush = Rush::kOff;  // attacks with blows
    std::vector<Tint> tints;
    std::filesystem::path space;  // 2048 x 1536: the sky and the planet, each 1024 x 1024, and below them pictures that only the original uses
};

// Looks where the original has them (content/features beside the game), in Modloader/Features and in the unpacked .rb2mod files. The last one wins.
Features find_features(const std::filesystem::path& modloader, std::vector<Diagnostic>& diagnostics);

}  // namespace rb2::modloader
