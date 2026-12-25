#pragma once
// Photo Mode of the original PC port: Back stops a Training fight and gives the player the camera. In other fights Back hides the health bars.
#include <cstdint>
#include <optional>
#include <span>

#include "world_draw.h"

std::span<Hook* const> PhotoModeHooks();
// The camera of the fight as the game keeps it. The roll is in radians, the field of view from top to bottom in degrees.
struct View {
    Vec eye, target;
    float roll = 0, fov = 60, aspect = 16 / 9.f;
};
std::optional<View> ReadView(const Memory& memory);
void WriteView(const Memory& memory, const View& view);
// Reads an XINPUT_STATE of the game's memory before the game does, null when it is not for the fight. True when nothing is left in it for the game.
bool PhotoPad(uint32_t user, uint8_t* state, bool fight);
bool PhotoHidesHud();
bool PhotoHidesEffects();
// To be told what the first view was drawn with: Photo Mode begins there, also when an attack has a camera of its own.
void PhotoSees(const Camera& camera);
