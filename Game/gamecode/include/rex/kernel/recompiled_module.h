#pragma once
#include <rex/ppc/image.h>
namespace rex::kernel {
struct RecompiledModule { constexpr RecompiledModule(const char*, const ppc::PPCImage&) {} };  // the program makes the real one
}
