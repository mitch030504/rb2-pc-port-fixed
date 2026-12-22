// Hands the translated game code to the program, see src/game_code.h.
#include "rb2_init.h"
#include "../src/game_code.h"

#ifdef _WIN32
#define EXPORT extern "C" __declspec(dllexport)
extern "C" int _fltused = 1;  // the compiler asks for it wherever there is floating point
#else
#define EXPORT extern "C" __attribute__((visibility("default")))
#endif

EXPORT const GameCode* rb2_game_code() {
    static GameCode code;
    const auto& i = kPPCImageConfig;
    auto text = i.recompiled_code();
    code = {GameCode::kVersion, sizeof(PPCContext), i.code_base, i.code_size, i.image_base, i.image_size, i.function_table_base,
            {}, i.func_mappings, i.call_usage, text.data(), text.data() + text.size()};
    for (int n = 0; n < 20; n++) code.section_digest[n] = i.section_digest[n];
    return &code;
}
