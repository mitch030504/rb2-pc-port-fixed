#pragma once
// The PC Settings menu over the game (F1, or Back + Start on a controller), and what its control settings do.
#include <rex/app/app.h>

#include <string>
#include <utility>
#include <vector>

rex::Result<void> RegisterPcSettings(rex::SettingsRegistry& settings);
rex::Result<void> AddPcMenu(rex::app::App& app);
// Whether the pictures of buttons have to be PlayStation's.
bool PlayStationIcons();
// Whether Ascend and Descend together start a Super Rise.
bool SuperRiseAssist();
// Whether bright light glows less, and whether copies of the picture are made without blur.
bool SoftBloom();
bool ThreeQuarters();
bool SharperImage();
// Whether a second picture is made for every tick.
bool Fps120();
bool LeavesOutPictures();  // when the graphics card is too slow
bool VSync();
// Whether it rains while a fighter is in Raging Soul.
bool RagingRain();
// Whether stones rise round a fighter who charges ki.
bool RisingRocks();
// Whether an ultimate attack on a weakened opponent is seen from space.
bool PlanetDestruction();
// Whether the select screen shows a list and fighters in 3D.
bool SparkingSelect();
bool FirstGameSelect();  // opens on the characters of Raging Blast 1
// The stage behind the fighters there and how they stand. `keep` writes it to the disk.
struct SelectView {
    int stage;
    bool at_ease;
};
SelectView GetSelectView();
void SetSelectView(SelectView view, bool keep);
// Draws a list over Map Select, of songs or stages, or without titles the hint that there is one. To be told every frame.
struct SongList {
    static constexpr int kPage = 11, kHintX = 560, kHintY = 143;
    std::vector<std::string> titles;
    int row = 0;
    std::string heading = "Songs";
    float right = 0;     // how far from its usual place
    std::string stages;  // the hint for the stages of mods, or empty
};
void ShowSongs(SongList list);
// Draws the menu of Photo Mode. To be told every frame.
struct PhotoMenu {
    std::vector<std::pair<std::string, std::string>> rows;  // name and value
    int row = 0;
    bool round = false;  // the camera goes round a player
};
void ShowPhotoMenu(PhotoMenu menu);
// How many of a team fight at once in Team Battle: 1 as in the game, 2, 3, or kRoyale: the rest of them are copies then.
constexpr int kRoyale = 50;
int TagTeam();
// Draws the names and the health of the partners in a Tag Team fight. To be told every frame.
struct TeamMember {
    std::string name;
    float health;
    bool right, chosen;  // on the second side; the one that the player fights
};
void ShowTeam(std::vector<TeamMember> team);
// Whether everything has to be unlocked in the save file, and the note that a save with that is being written.
bool UnlockAll();
void UnlockedAll();
// The game's online modes between PCs: whether they are on, where to look for a match besides the own network, and who the player is there.
bool Online();
std::string OnlineAddress();
std::string OnlineName();
uint16_t OnlinePort();
void TellPlayer(const char* text);  // in a box, and waits until it is closed
// Changes what the game reads from a controller: an XINPUT_STATE in the game's memory, or null when there is no controller.
void EditPad(uint32_t user, uint8_t* state, bool fight);
