// Text and file system helpers that never throw; anything unreadable counts as "no".
#pragma once
#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace rb2::modloader {

inline std::string utf8(const std::filesystem::path& path) {
    const auto text = path.u8string();
    return {text.begin(), text.end()};
}
inline std::string lower(std::string text) {
    for (char& c : text)
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    return text;
}
inline std::filesystem::path from_utf8(const std::string& text) { return std::u8string(text.begin(), text.end()); }
inline bool is_link(const std::filesystem::path& path) {
#ifdef _WIN32  // junctions too, which std::filesystem does not report as links
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT);
#else
    std::error_code error;
    return std::filesystem::is_symlink(path, error);
#endif
}
inline bool is_file(const std::filesystem::path& path) {
    std::error_code error;
    return std::filesystem::is_regular_file(path, error);
}
inline bool is_folder(const std::filesystem::path& path) {
    std::error_code error;
    return std::filesystem::is_directory(path, error);
}
inline bool is_inside(const std::filesystem::path& path, const std::filesystem::path& folder) {
    std::error_code error;
    const auto inner = std::filesystem::weakly_canonical(path, error), outer = error ? inner : std::filesystem::weakly_canonical(folder, error);
    return !error && std::mismatch(outer.begin(), outer.end(), inner.begin(), inner.end()).first == outer.end();
}

// A folder or file that really lies inside the mod.
inline bool is_own_folder(const std::filesystem::path& path, const std::filesystem::path& mod) { return is_inside(path, mod) && !is_link(path) && is_folder(path); }
inline bool is_own_file(const std::filesystem::path& path, const std::filesystem::path& mod) { return is_inside(path, mod) && !is_link(path) && is_file(path); }

// Where the original port keeps what a player took from their own Raging Blast 1: characters, maps and shaders.
inline std::filesystem::path first_game_folder(const std::filesystem::path& modloader, std::string name) {
    for (char& c : name) c |= 0x20;
    return modloader.parent_path() / "content" / "rb1" / name;
}

// The folders of this name of the player, of the unpacked .rb2mod files and of Raging Blast 1.
inline std::vector<std::filesystem::path> folders_of(const std::filesystem::path& modloader, const char* name) {
    std::vector<std::filesystem::path> folders{modloader / name};
    std::error_code error;
    for (const auto& entry : std::filesystem::directory_iterator(modloader / "Cache" / "Rb2Mods", error)) folders.push_back(entry.path() / name);
    std::sort(folders.begin() + 1, folders.end());
    if (auto first = first_game_folder(modloader, name); is_folder(first)) folders.push_back(std::move(first));
    return folders;
}

}  // namespace rb2::modloader
