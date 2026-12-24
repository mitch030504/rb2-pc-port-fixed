#pragma once
#include <rex/ppc/context.h>  // the rest of this header is not used by the game code

namespace rex::ppc {
inline constexpr u32 kRedZone = 1344;  // bytes under r1 that a function may use without moving it
}
