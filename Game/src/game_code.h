#pragma once
// The border between the program and the game's translated code, which every player builds from their own disc into a
// library next to the program. Only plain types cross it, so the two may come from different compilers.
#include <cstdint>

// A function of the game that the program may replace. While *replacement is null the game's own function runs.
struct GameHook {
    uint32_t address;
    void* original;     // PPCFunc*
    void** replacement;
};

struct GameCode {
    static constexpr uint32_t kVersion = 2;  // raise it when anything below or in the SDK changes
    uint32_t version;
    uint32_t context_size;  // of PPCContext, to notice another SDK
    uint32_t code_base, code_size, image_base, image_size, function_table_base;
    uint8_t section_digest[20];
    const void* func_mappings;
    const void* call_usage;
    const uint8_t* code_begin;
    const uint8_t* code_end;
    const GameHook* hooks;  // up to a row with address 0
};

using GetGameCode = const GameCode*();  // exported as rb2_game_code
