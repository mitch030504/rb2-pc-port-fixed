#pragma once
// Planet Destruction as the original port shows it, for players who copied its files: with its own path for the camera, and an effect in the game's
// own form that runs there. Without them planet_destruction draws a scene of its own.
#include <cstdint>
#include <span>

#include "world_draw.h"

struct SpaceShot {
    bool beam;  // or one that explodes
    uint32_t character, attack, attacker;
    Vec tint;
    uint32_t sky, planet;  // textures
};
// False when a file is missing: nothing has changed then.
bool StartSpaceFilm(const PPCContext& ctx, uint8_t* base, const SpaceShot& shot);
// Each tick of the fight, with the time in the scene.
void TickSpaceFilm(const Memory& memory, int time);
void EndSpaceFilm(const PPCContext& ctx, uint8_t* base);
bool SpaceFilmRuns();  // no fighters, no health bars then
// Puts the camera where the film has it. False without a film.
bool SpaceCamera(const Memory& memory);
// The sky and the planet, before the effects are drawn.
void DrawSpace(PPCContext& ctx, uint8_t* base, uint32_t list);
// Whether a particle is not to be seen now: (its definition).
bool SpaceHides(uint32_t record);
std::span<Hook* const> SpaceFilmHooks();
