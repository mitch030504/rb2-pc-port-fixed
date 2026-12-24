#pragma once
// A replaced function of the game, and the game's memory. For the files that hold hooks.
#include <cstdint>
#include <initializer_list>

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
