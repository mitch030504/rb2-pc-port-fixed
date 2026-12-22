#pragma once
#include <rex/platform.h>
#include <rex/types.h>
namespace rex::platform {
// A section of a loaded Windows library, found through its PE header. The name must be 8 characters long.
inline std::span<const u8> FindImageSection(const void* image, const char* name) {
    auto base = static_cast<const u8*>(image);
    auto word = [](const u8* at) { u32 v; memcpy(&v, at, 4); return v; };
    const u8* pe = base + word(base + 0x3C);
    const u8* section = pe + 24 + (word(pe + 20) & 0xFFFF);
    for (u32 left = word(pe + 4) >> 16; left; left--, section += 40)
        if (!__builtin_memcmp(section, name, 8)) return {base + word(section + 12), base + word(section + 12) + word(section + 8)};
    return {};
}
}  // namespace rex::platform
