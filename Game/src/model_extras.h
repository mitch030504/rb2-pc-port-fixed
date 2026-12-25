#pragma once
// What lies beside models that were converted from other games, in a fight: the faces, and the shaders of Raging Blast 1.
#include <span>

#include "hook.h"

std::span<Hook* const> ModelExtrasHooks();
// Events 50 and 52 of a moveset, for a side 0 or 1: a track of its face in an intro (less than 0 ends it), and that the voice of the intro begins now.
void PlayFaceTrack(const Memory& memory, uint32_t side, float number);
void SayIntroLine(const PPCContext& ctx, uint8_t* base, uint32_t side);
