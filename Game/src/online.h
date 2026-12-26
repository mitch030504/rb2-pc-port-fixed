#pragma once
// The game's own online modes between two PCs, without Xbox LIVE.
#include <span>

#include "hook.h"

std::span<Hook* const> OnlineHooks();
