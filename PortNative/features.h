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
    float hp_percent = 45, resume_speed = 4;
    std::vector<Tint> tints;
};

// Looks where the original has them (content/features beside the game), in Modloader/Features and in the unpacked .rb2mod files. The last one wins.
Features find_features(const std::filesystem::path& modloader, std::vector<Diagnostic>& diagnostics);

}  // namespace rb2::modloader
