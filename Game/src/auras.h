// Auras from mods, in the place of the game's own.
#pragma once
#include <optional>
#include <span>

#include "world_draw.h"

// Once per tick of a fight. `ground` is the height of the ground below the fighter, if it is near.
void AuraTick(PPCContext& ctx, uint8_t* base, uint32_t player, std::optional<Ground> ground);
void DrawAura(PPCContext& ctx, uint8_t* base, uint32_t list, const Camera& camera, uint32_t player);

std::span<Hook* const> AuraHooks();
