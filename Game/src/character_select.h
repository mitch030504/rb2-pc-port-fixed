#pragma once
// Added characters on pages of their own in the game's select screen: LB and RB turn the page.
#include <array>
#include <cstdint>
#include <span>
#include <string>

#include "../../PortNative/added_characters.h"
#include "hook.h"

constexpr uint32_t kUp = 0x1001, kDown = 0x2002, kLeft = 0x4004, kRight = 0x8008;  // directions, as the menus of this screen get them
inline Hook move_sound{0x822AC328, nullptr};  // of a menu of this screen
std::span<Hook* const> CharacterSelectHooks();
std::string PageText(uint32_t player);  // which page a player has in the game's grid, empty when there is nothing to say

// The characters as a list, for the "Sparking! ZERO" style. Items are places in the grid, and from kGameItems on added characters.
constexpr int kGameItems = 68;
int AddedItems();
int FirstGameItems();  // of those, the first ones: characters of Raging Blast 1
int ItemUnderCursor(uint8_t* base, uint32_t player);
const std::array<int, kGameItems>& GameItems(uint8_t* base);  // in the order of the list
uint32_t ItemPicture(PPCContext& ctx, uint8_t* base, int item);
bool ItemOpen(uint8_t* base, int item);
// What the game may know of a character's forms while an added one is chosen directly: a record with that character alone. 0 at other times.
uint32_t OneForm(uint8_t* base, uint32_t character);

// In hooks.cpp. Shows an added form as the one under the cursor of a menu of this screen: its name and big picture.
void ShowCharacter(PPCContext& ctx, uint8_t* base, uint32_t menu, const rb2::modloader::AddedForm& form);
// The added form that a row of choices stands for, or null.
const rb2::modloader::AddedForm* GetAddedChoice(uint8_t* base, uint32_t row);
// The same for the two sides of the next fight of a tournament, five each: (0..9). Its table knows only the character that a form starts from.
uint32_t TournamentFighter(uint8_t* base, uint32_t member);  // where the table has the fighter, or 0 outside of a tournament
const rb2::modloader::AddedForm* GetAddedFighter(uint8_t* base, uint32_t fighter);
// The characters are chosen, so the pictures of characters that the game loads now are those for the versus screen.
void SelectionDone();
void SetAddedChoice(uint8_t* base, uint32_t row, const rb2::modloader::AddedForm& form);
