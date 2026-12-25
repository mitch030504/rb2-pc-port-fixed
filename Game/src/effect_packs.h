#pragma once
// Effects of Xenoverse 2 that mods bring (.xv2pack), played by the library RB2Effects.
#include <span>

#include "../../PortNative/effect_packs.h"
#include "world_draw.h"

// The pictures of all effects of mods stay in the console's memory, which the game shares. So this is how large the next one may be.
uint32_t EffectPictureLimit();
// Puts one there, or `into` a texture of the same size. Null without memory. `edges`: what happens outside the picture, two bits for each direction;
// 0 begins again, 1 mirrored, 2 the last pixel. `dark`: black, and as thick as the picture is bright.
Texture PutEffectPicture(uint8_t* base, const rb2::modloader::PlainPicture& plain, int32_t edges, bool dark, Texture into = {});
std::span<Hook* const> EffectPackHooks();
