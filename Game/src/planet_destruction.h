#pragma once
// Planet Destruction of the original PC port: an ultimate attack on a weakened opponent is seen from space for five seconds.
#include "world_draw.h"

inline Hook clip_percent{0x82190D60, nullptr};  // how much of a fighter's animation is over
void TickPlanetDestruction(PPCContext& ctx, uint8_t* base);
// True when it covers the whole view.
bool DrawPlanetDestruction(PPCContext& ctx, uint8_t* base, uint32_t list, const Camera& camera);
