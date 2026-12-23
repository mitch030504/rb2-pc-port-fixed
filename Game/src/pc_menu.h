#pragma once
// The PC Settings menu over the game (F1, or Back + Start on a controller), and what its control settings do.
#include <rex/app/app.h>

rex::Result<void> RegisterPcSettings(rex::SettingsRegistry& settings);
rex::Result<void> AddPcMenu(rex::app::App& app);
// Whether the pictures of buttons have to be PlayStation's.
bool PlayStationIcons();
// Whether Ascend and Descend together start a Super Rise.
bool SuperRiseAssist();
// Whether bright light glows less, and whether copies of the picture are made without blur.
bool SoftBloom();
bool SharperImage();
// Whether everything has to be unlocked in the save file, and the note that a save with that is being written.
bool UnlockAll();
void UnlockedAll();
// Changes what the game reads from a controller: an XINPUT_STATE in the game's memory, or null when there is no controller.
void EditPad(uint32_t user, uint8_t* state, bool fight);
