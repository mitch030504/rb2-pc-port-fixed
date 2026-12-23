#pragma once
// Replaces functions of the game. The list of functions that can be replaced is gamecode/hooks.inc.
#include <rex/ppc/context.h>

#include "game_code.h"

bool InstallHooks(const GameCode& code);  // false if one of them has no place in this library
