#pragma once
// Named by a header of clang, not used.
#include "small_std.h"
extern "C" void* _aligned_malloc(size_t, size_t);
extern "C" void _aligned_free(void*);
