#pragma once
// Planet Destruction of the original PC port: an ultimate attack on a weakened opponent is seen from space for five seconds.
#include "world_draw.h"

inline Hook clip_percent{0x82190D60, nullptr};  // how much of a fighter's animation is over
// Starts a sound effect: (manager, bank, number, 0 in r9 and r10; volume, two numbers for the place).
void PlayEffect(PPCContext& __restrict ctx, uint8_t* base);
inline Hook play_effect{0x82189868, PlayEffect};
void TickPlanetDestruction(PPCContext& ctx, uint8_t* base);
// True when it covers the whole view.
bool DrawPlanetDestruction(PPCContext& ctx, uint8_t* base, uint32_t list, const Camera& camera);
