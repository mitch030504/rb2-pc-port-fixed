#pragma once
// What the generated file rb2_init.cpp fills in. The program itself has its own copy of this in the SDK, so the two never
// share this struct: game_code.h is the border between them.
#include <rex/ppc/recompiled_code.h>
namespace rex::ppc {
struct PPCCodegenFlags { bool skip_lr, ctr_as_local, xer_as_local, reserved_as_local, skip_msr, cr_as_local, non_argument_as_local, non_volatile_as_local; };
struct PPCCallUsage { u32 address; u8 gpr_mask; u16 fpr_mask; };
struct PPCImage {
    u32 code_base, code_size, image_base, image_size, function_table_base;
    const PPCFuncMapping* func_mappings;
    bool shim_heap;
    PPCCodegenFlags codegen_flags;
    std::span<const u8> (*recompiled_code)();
    const PPCCallUsage* call_usage;
    std::array<u8, 20> section_digest;
};
}  // namespace rex::ppc
