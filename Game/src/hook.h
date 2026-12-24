#pragma once
// A replaced function of the game, and the game's memory. For the files that hold hooks.
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <string>

#include "hooks.h"

struct Hook {
    uint32_t address;
    PPCFunc* run;             // null: only to call the game's function
    PPCFunc* game = nullptr;  // the game's own function
};

// The game's memory, which is big-endian.
struct Memory {
    uint8_t* base;
    uint32_t get(uint32_t at) const { return __builtin_bswap32(*reinterpret_cast<uint32_t*>(base + at)); }
    void set(uint32_t at, uint32_t value) const { *reinterpret_cast<uint32_t*>(base + at) = __builtin_bswap32(value); }
    void set16(uint32_t at, uint16_t value) const { *reinterpret_cast<uint16_t*>(base + at) = __builtin_bswap16(value); }
    uint16_t get16(uint32_t at) const { return __builtin_bswap16(*reinterpret_cast<uint16_t*>(base + at)); }
};

// Writes a text as the game keeps its own: UTF-16, little-endian, with its mark in front. Takes 2 * (longest + 2) bytes. A "%" would ask for a number.
inline void write_text(uint8_t* base, uint32_t at, const std::string& utf8, size_t longest) {
    const auto put = [&](char16_t letter) { base[at] = uint8_t(letter), base[at + 1] = uint8_t(letter >> 8), at += 2; };
    put(0xFEFF);
    for (const char16_t letter : std::filesystem::path(std::u8string(utf8.begin(), utf8.end())).u16string().substr(0, longest)) put(letter == u'%' ? u' ' : letter);
    put(0);
}

// The number under which a text of our own is among those of the game that start at `texts`: 48 * number leads to an entry with the way to the
// text. Any distance in 32 bits can be such a number, as long as it is a multiple of 16. `at` is such a place, with room for text_size() bytes.
constexpr uint32_t text_size(uint32_t longest) { return (16 + 2 * (longest + 2) + 15) & ~15u; }
inline uint32_t own_text(uint8_t* base, uint32_t texts, uint32_t at, const std::string& text, uint32_t longest) {
    constexpr uint32_t kThird = 0xAAAAAAB, kAll = 0xFFFFFFF;
    write_text(base, at + 16, text, longest);
    Memory{base}.set(at, at + 16 - texts);
    return (at - 16 - texts) / 16 * kThird & kAll;
}

// The kind of fight; 7 and 8 are online.
inline uint32_t battle_mode(const Memory& memory) {
    const uint32_t setup = memory.get(0x8264C384), fight = setup ? memory.get(setup) : 0;
    return fight ? memory.get(fight + 16) : 0;
}

// Calls a function of the game from a hook, whose own registers stay as they are.
inline uint32_t call(const Hook& hook, const PPCContext& ctx, uint8_t* base, std::initializer_list<uint32_t> arguments) {
    PPCContext own = ctx;
    PPCRegister* const registers[] = {&own.r3, &own.r4, &own.r5, &own.r6, &own.r7, &own.r8};
    size_t i = 0;
    for (const uint32_t argument : arguments) registers[i++]->u64 = argument;
    hook.game(own, base);
    return own.r3.u32;
}
