// Reads the game's texture packages (SPR3). The pixels are in a file next to them (.vram).
#pragma once
#include <cstdint>
#include <cstring>
#include <span>
#include <string_view>

namespace rb2::modloader {

inline uint32_t big(const uint8_t* at) { return uint32_t(at[0]) << 24 | at[1] << 16 | at[2] << 8 | at[3]; }
inline uint32_t big16(const uint8_t* at) { return uint32_t(at[0]) << 8 | at[1]; }

// Calls use(name, head) for each texture. The head has 48 bytes: flags, place and size of the pixels, width, height, and at 32 how they are kept.
template <typename Use>
void for_textures(std::span<uint8_t> package, Use&& use) {
    if (package.size() < 64 || std::memcmp(package.data(), "SPR3", 4) != 0) return;
    // After 64 bytes: kinds of things, names, a list of all things and their data.
    const uint64_t names = 64 + uint64_t(big(&package[20])), list = names + big(&package[24]), data = list + big(&package[28]);
    if (data > package.size()) return;
    for (uint64_t at = list; at + 32 <= data; at += 32) {
        const uint64_t name = names + big(&package[at + 8]), head = data + big(&package[at + 12]);
        if (std::memcmp(&package[at], "TX2D", 4) != 0 || name >= list || head + 48 > package.size()) continue;
        const auto* const text = reinterpret_cast<const char*>(&package[name]);
        use(std::string_view(text, strnlen(text, list - name)), &package[head]);
    }
}

}  // namespace rb2::modloader
