#pragma once
// The second look of a fighter, for events of kind 49 in a moveset. While it is on, a material "BODY" looks like "BODY#alt" of the same model, a
// picture "x.tga" like "x.tga#alt", and "x.tga#fade" goes from the look of "x.tga" to its own. The changed materials glow in a pulse.
#include <cstdint>
#include <span>

struct Hook;
struct Memory;
std::span<Hook* const> SecondLookHooks();
void SetSecondLook(const Memory& memory, uint32_t side, uint32_t model, bool on, float seconds);
// Once per side and tick.
void TickSecondLook(const Memory& memory, uint32_t side, uint32_t model);
