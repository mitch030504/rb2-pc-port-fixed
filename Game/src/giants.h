#pragma once
// Characters whose parameter hit_box is 2 or more are giants: they can be hit and hit others over their whole height, and the camera makes room for them.
#include <cstdint>
#include <span>

struct Hook;
struct Memory;
// For each model, when its bones have their places.
void MeasureGiant(const Memory& memory, uint32_t model);
bool IsGiant(const Memory& memory, uint32_t place);  // 0..7
std::span<Hook* const> GiantHooks();
