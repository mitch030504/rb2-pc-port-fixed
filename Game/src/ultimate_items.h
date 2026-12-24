// Items for Ultimate Customize from mods. They take rows of the game's own tables that it does not use, so its menu, save and fights know them.
#pragma once
#include <span>

#include "hook.h"

std::span<Hook* const> UltimateItemHooks();
