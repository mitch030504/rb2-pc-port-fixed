#pragma once
#define REX_ASSERT(...) ((void)0)
#define REX_STATIC_ASSERT_SIZE(type, bytes) static_assert(sizeof(type) == (bytes))
