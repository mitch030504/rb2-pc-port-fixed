#pragma once
// The small pictures of characters in the menus and beside the health bars. The game has them in a few packages, by the number of the character. For
// an added form there is a number of its own, which gives the mod's picture if there is one, else that of the base game's character that it looks like.
#include <cstdint>
#include <span>

#include "hook.h"
#include "mods.h"

// The picture of a form in one of these packages.
uint32_t SmallPicture(PPCContext& ctx, uint8_t* base, uint32_t package, const rb2::modloader::AddedForm& form, bool chart = false);
// To use where the game itself takes the number of a picture. It fits into 16 bits. The form must be one of GetAddedCharacters()->forms().
uint32_t PictureNumber(const rb2::modloader::AddedForm& form);
std::span<Hook* const> SmallPictureHooks();
