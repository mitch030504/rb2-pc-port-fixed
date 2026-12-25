// Lays the files of mods over the game's archives.
#pragma once
#include <filesystem>
#include <memory>
#include <span>

#include <rex/filesystem/file_system_provider.h>

#include "../../PortNative/added_characters.h"
#include "../../PortNative/auras.h"
#include "../../PortNative/button_icons.h"
#include "../../PortNative/features.h"
#include "../../PortNative/model_files.h"
#include "../../PortNative/stages.h"
#include "../../PortNative/ultimate_items.h"

// Goes through modloader/ and logs what it finds. Null when no mod changes a file of the game.
std::shared_ptr<rex::filesystem::IFileSystemProvider> FindMods(const std::filesystem::path& game, const std::filesystem::path& modloader);

// After FindMods. The PlayStation button pictures of this disc, or null when they are not on it.
const rb2::modloader::ButtonIcons* GetButtonIcons();
// After FindMods. A file of the archive with the menus, by its number. Throws std::runtime_error.
rb2::modloader::Bytes ReadProgressFile(uint32_t number);
// After FindMods. Null when no mod adds a character that can be used.
const rb2::modloader::AddedCharacters* GetAddedCharacters();
// Gives these forms numbers in the game, for its menus or for a fight, where `others` are the base game's characters: see AddedCharacters::seat().
void SeatForMenu(uint8_t* base, std::span<const rb2::modloader::AddedForm* const> forms);
void SeatForFight(uint8_t* base, std::span<const rb2::modloader::AddedForm* const> forms, std::span<const uint32_t> others);
// After FindMods. The shaders of characters from the player's own Raging Blast 1, or empty.
const rb2::modloader::Bytes& GetFirstGameShaders();
// The files of added characters and stages are behind the archive of characters. The game gets numbers for them that go on from the archive's last one.
struct AddedFilePlace {
    uint32_t number;
    uint64_t position, size;  // in the archive
};
const AddedFilePlace* GetAddedFile(const std::filesystem::path& file);
const AddedFilePlace* GetAddedFile(uint32_t number);
// After FindMods. The stages that mods add; their files are among the added ones, too.
const std::vector<rb2::modloader::Stage>& GetStages();
const rb2::modloader::Stage* CurrentStage(uint8_t* base);  // the one that is played, or null for the game's own
const rb2::modloader::Props& GetProps();
const std::vector<std::filesystem::path>& GetSongs();  // that mods add, the same way
const std::vector<rb2::modloader::Aura>& GetAuras();
const rb2::modloader::Features& GetFeatures();
const rb2::modloader::ModelFiles& GetModelFiles();
const rb2::modloader::UltimateItems& GetUltimateItems();
const std::filesystem::path& GetModloader();  // the folder
std::filesystem::path GetUltimateFile(const char* name);  // in Modloader/UltimateCustomize, for what the port itself remembers
std::string GetSoundName(uint32_t number);  // of a file in the archive of sounds
