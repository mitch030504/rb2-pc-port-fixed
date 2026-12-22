#pragma once
#include <rex/types.h>
namespace rex {
class REX_API Clock { public: static u64 QueryGuestTickCount(); };
}
