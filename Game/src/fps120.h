#pragma once
// Two pictures per tick of the game, for 120 a second.
#include <span>

struct Hook;
std::span<Hook* const> Fps120Hooks();
