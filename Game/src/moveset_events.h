#pragma once
// Events in the movesets of mods that the game itself does not know: teleport, own effects, triggers of an attack's effects, sounds of an intro,
// props and second looks.
#include <cstdint>
#include <span>

struct Hook;
struct PPCContext;
std::span<Hook* const> MovesetEventHooks();
// Once per side and tick of a fight, after the game has done its own events.
void MovesetEvents(const PPCContext& ctx, uint8_t* base, uint32_t view);
