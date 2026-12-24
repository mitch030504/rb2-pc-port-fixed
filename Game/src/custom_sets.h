// The three sets of attacks and items that the player makes in Ultimate Customize, for added characters. The save file only has room for the game's own.
#pragma once
#include <array>
#include <cstdint>
#include <span>

#include "hook.h"

struct CustomSet {
    std::array<uint32_t, 10> items;  // ~0 is none
    std::array<uint32_t, 5> skills;
    std::array<uint32_t, 2> power;
};
const CustomSet* GetCustomSet(uint32_t form, uint32_t set);  // of an added character's form, null if the player has made none

std::span<Hook* const> CustomSetHooks();
