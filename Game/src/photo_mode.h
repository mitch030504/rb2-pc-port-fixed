#pragma once
// Photo Mode of the original PC port: Back stops a Training fight and gives the player the camera. In other fights Back hides the health bars.
#include <cstdint>
#include <span>

struct Camera;
struct Hook;
std::span<Hook* const> PhotoModeHooks();
// Reads an XINPUT_STATE of the game's memory before the game does, null when it is not for the fight. True when nothing is left in it for the game.
bool PhotoPad(uint32_t user, uint8_t* state, bool fight);
bool PhotoHidesHud();
bool PhotoHidesEffects();
// To be told what the first view was drawn with: Photo Mode begins there, also when an attack has a camera of its own.
void PhotoSees(const Camera& camera);
