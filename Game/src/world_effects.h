#pragma once
// Effects of the original PC port that are drawn into the 3D world of a fight: Raging Rain and Rising Rocks.
#include <span>

struct Hook;
std::span<Hook* const> WorldEffectHooks();
