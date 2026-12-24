#pragma once
// Fighters in 3D on the select screen.
#include <cstdint>
#include <span>

#include "hook.h"

std::span<Hook* const> SelectFightersHooks();

// The select screen is open in the "Sparking! ZERO" style. The setting counts from the next time that it opens.
bool SparkingScreen();
// Where the fighters stand: in the middle of the part between these places of the screen (0 to 1280).
void SetFightersRoom(float left, float right);
