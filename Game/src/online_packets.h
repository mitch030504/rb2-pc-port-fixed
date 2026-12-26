#pragma once

// What online.cpp sends to the other PC, and how it is read again. It can come from anybody, so nothing in it is believed before it is checked.

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace online {

// Raise it whenever a change makes fights go another way: two PCs only stay in step with the same rules.
inline constexpr uint8_t kVersion = 1;
enum Kind : uint8_t { kFind = 1, kFound, kData };
inline constexpr size_t kPacket = 1400, kInfo = 60, kKey = 44;

struct Writer {  // big-endian, as in the game's memory
    std::vector<uint8_t> out;
    void bytes(const void* from, size_t size) { out.insert(out.end(), static_cast<const uint8_t*>(from), static_cast<const uint8_t*>(from) + size); }
    void number(uint32_t value) { for (int bits = 24; bits >= 0; bits -= 8) out.push_back(uint8_t(value >> bits)); }
};
struct Reader {  // once the packet is too short, all that follows is zero and `good` is false
    const uint8_t* at;
    size_t left;
    bool good = true;
    void bytes(void* to, size_t size) {
        if (!size) return;
        if (!(good = good && size <= left)) return void(std::memset(to, 0, size));
        std::memcpy(to, at, size), at += size, left -= size;
    }
    uint32_t number() { uint8_t in[4]; bytes(in, 4); return uint32_t(in[0]) << 24 | in[1] << 16 | in[2] << 8 | in[3]; }
};

// In front of every packet between two PCs.
struct Head {
    Kind kind = kFind;
    uint16_t from_port = 0, to_port = 0;  // of the game's sockets
    uint32_t from = 0, to = 0;            // players, as addresses 10.x.y.z
    std::array<uint8_t, 8> match{};       // a part of the match's key
};
inline void write(Writer& to, const Head& head) {
    to.bytes("RB2O", 4), to.number(uint32_t(kVersion) << 8 | head.kind), to.number(uint32_t(head.from_port) << 16 | head.to_port), to.number(head.from), to.number(head.to);
    to.bytes(head.match.data(), head.match.size());
}
inline std::optional<Head> read_head(Reader& from) {
    char mark[4];
    from.bytes(mark, 4);
    const uint32_t kind = from.number(), ports = from.number();
    Head head{Kind(kind & 0xFF), uint16_t(ports >> 16), uint16_t(ports), from.number(), from.number()};
    from.bytes(head.match.data(), head.match.size());
    if (!from.good || std::memcmp(mark, "RB2O", 4) || kind >> 8 != kVersion) return std::nullopt;
    return head;
}

// A match as others get to know it: what the game keeps about it in an XSESSION_SEARCHRESULT.
struct Match {
    std::array<uint8_t, kInfo> info{};  // XSESSION_INFO: its number, the address of the one who made it, its key
    uint32_t open = 0, open_private = 0, filled = 0, filled_private = 0, mods = 0;  // mods: see mods_mark()
    std::map<uint32_t, uint32_t> contexts;
    std::map<uint32_t, std::array<uint8_t, 16>> properties;  // XUSER_DATA
    std::vector<uint8_t> word;                               // what its maker lets others know while they still look
    uint32_t host() const { return 10u << 24 | info[5] << 16 | info[6] << 8 | info[7]; }
};
inline void write(Writer& to, const Match& match) {
    to.bytes(match.info.data(), kInfo);
    for (const uint32_t value : {match.open, match.open_private, match.filled, match.filled_private, match.mods, uint32_t(match.contexts.size()), uint32_t(match.properties.size()), uint32_t(match.word.size())}) to.number(value);
    for (const auto& [id, value] : match.contexts) to.number(id), to.number(value);
    for (const auto& [id, value] : match.properties) to.number(id), to.bytes(value.data(), value.size());
    to.bytes(match.word.data(), match.word.size());
}
inline std::optional<Match> read_match(Reader from) {
    Match match;
    from.bytes(match.info.data(), kInfo);
    for (uint32_t* value : {&match.open, &match.open_private, &match.filled, &match.filled_private, &match.mods}) *value = from.number();
    const uint32_t contexts = from.number(), properties = from.number(), size = from.number();
    if (!from.good || contexts > from.left / 8 || properties > from.left / 20 || size > from.left) return std::nullopt;
    for (uint32_t i = 0; i < contexts; i++) { const uint32_t id = from.number(); match.contexts[id] = from.number(); }
    for (uint32_t i = 0; i < properties; i++) { const uint32_t id = from.number(); from.bytes(match.properties[id].data(), 16); }
    if (from.good && size <= from.left) match.word.resize(size), from.bytes(match.word.data(), size);
    else return std::nullopt;
    return match;
}

// Both players need the same mods: a number for the names and sizes of all their files, and for what is in the small ones, where values are.
// Without the folders in which nothing changes a fight, and without mods that are switched off.
inline uint32_t mods_mark(const std::filesystem::path& modloader) {
    namespace fs = std::filesystem;
    std::vector<std::string> files;
    std::error_code error;
    for (fs::recursive_directory_iterator it(modloader, error), end; !error && it != end; it.increment(error)) {
        const std::u8string name = it->path().lexically_relative(modloader).generic_u8string();
        std::error_code unreadable;
        if (it->is_directory(unreadable)) {
            const std::u8string last = it->path().filename().u8string();
            const bool top = it.depth() == 0;
            if (last == u8"Disabled" || (top && (last == u8"Cache" || last == u8"Music" || last == u8"CharacterSelect" || last == u8"UltimateCustomize" || last == u8"ModManager"))) it.disable_recursion_pending();
        } else if (it->is_regular_file(unreadable)) {
            const uintmax_t size = it->file_size(unreadable);
            std::string all(name.begin(), name.end());
            all += '\0' + std::to_string(size) + '\0';
            if (size <= 256 * 1024) {
                std::ifstream file(it->path(), std::ios::binary);
                all.append(std::istreambuf_iterator<char>(file), {});
            }
            files.push_back(std::move(all));
        }
    }
    std::sort(files.begin(), files.end());
    uint32_t sum = 2166136261;  // FNV-1a
    for (const std::string& file : files) for (const char letter : file) sum = (sum ^ uint8_t(letter)) * 16777619;
    return sum;
}

}  // namespace online
