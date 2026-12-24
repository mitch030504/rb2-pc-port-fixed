#pragma once
// What mods set for single forms of a character: sounds and faces of a transformation, lines before and after a fight, and cancels.
#include <span>

struct Hook;
std::span<Hook* const> FormExtrasHooks();
