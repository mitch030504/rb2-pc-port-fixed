// Hands the translated game code to the program, see src/game_code.h.
#include "rb2_init.h"
#include "../src/game_code.h"

#ifdef _WIN32
#define EXPORT extern "C" __declspec(dllexport)
extern "C" int _fltused = 1;  // the compiler asks for it wherever there is floating point
#else
#define EXPORT extern "C" __attribute__((visibility("default")))
#endif

// After "cmpwi rN,100" where that means "is it a character?", see rb2_manifest.toml. Added ones are 101 to 127; 100 is nobody.
void CompareCharacter(PPCRegister& number, PPCCRRegister& result) {
    result.lt = number.s32 < 128 && number.s32 != 100;
    result.gt = !result.lt;
    result.eq = 0;
}

// After the test of a bone's bit in a mask that has only 256, see rb2_manifest.toml.
void CheckMarkedBone(PPCRegister& bone, PPCRegister& marked) {
    if (bone.u32 > 255) marked.u64 = 0;
}

#define HOOK(address)                                                                        \
    static PPCFunc* replacement_##address;                                                   \
    REX_RECOMPILED_CODE_SECTION REX_EXTERN(sub_##address) {                                  \
        PPCFunc* const run = __atomic_load_n(&replacement_##address, __ATOMIC_RELAXED);      \
        run ? run(ctx, base) : __imp__sub_##address(ctx, base);                              \
    }
#include "hooks.inc"
#undef HOOK

#define HOOK(address) {0x##address, (void*)__imp__sub_##address, (void**)&replacement_##address},
static const GameHook hooks[] = {
#include "hooks.inc"
    {}};
#undef HOOK

EXPORT const GameCode* rb2_game_code() {
    static GameCode code;
    const auto& i = kPPCImageConfig;
    auto text = i.recompiled_code();
    code = {GameCode::kVersion, sizeof(PPCContext), i.code_base, i.code_size, i.image_base, i.image_size, i.function_table_base,
            {}, i.func_mappings, i.call_usage, text.data(), text.data() + text.size(), hooks};
    for (int n = 0; n < 20; n++) code.section_digest[n] = i.section_digest[n];
    return &code;
}
