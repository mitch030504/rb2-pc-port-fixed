#pragma once
// Effects that mods bring as .xv2fx (made for this port's original) and .szfx (of Sparking! ZERO).
#include <cstdint>

struct PPCContext;
// Draws one when the `particle` stands for it, says the `record` of what it is. `matrix`: where the game would draw it.
bool DrawOtherEffect(PPCContext& ctx, uint8_t* base, uint32_t particle, uint32_t record, uint32_t matrix);
