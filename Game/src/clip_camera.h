#pragma once
// Movements that bring their own camera, in attacks and in the intro.
#include <cstdint>
#include <span>

struct Hook;
struct Memory;
std::span<Hook* const> ClipCameraHooks();
// Leaves the camera of a side's present movement to the game, or takes it back.
void CutClipCamera(const Memory& memory, uint32_t side, bool cut);
// Whether a side is not drawn: the opponent, while the camera shows the start of an attack.
bool IsHiddenByCamera(const Memory& memory, uint32_t side);
