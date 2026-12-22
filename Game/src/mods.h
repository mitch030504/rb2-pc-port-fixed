// Lays the files of mods over the game's archives.
#pragma once
#include <filesystem>
#include <memory>

#include <rex/filesystem/file_system_provider.h>

// Goes through modloader/ and logs what it finds. Null when no mod replaces a file of the game.
std::shared_ptr<rex::filesystem::IFileSystemProvider> FindMods(const std::filesystem::path& game, const std::filesystem::path& modloader);
