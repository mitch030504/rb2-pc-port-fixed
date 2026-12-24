#pragma once
// The "Sparking! ZERO" style of the select screen: the characters as a list at the side.
#include <span>

#include "hook.h"

std::span<Hook* const> CharacterListHooks();
// The small menu for the stage and how the fighters stand: takes the keys of a player while he has it open, Y opens it.
bool ViewMenu(uint32_t player, uint32_t buttons, uint32_t directions, bool confirm, bool cancel);
