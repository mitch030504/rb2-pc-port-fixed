#pragma once
// A controller's state as the game reads it (XINPUT_STATE, big-endian): packet, buttons, two triggers, four stick axes.
#include <cstdint>
#include <cstring>

namespace pad {

enum : uint32_t {
    kUp = 1, kDown = 2, kLeft = 4, kRight = 8, kStart = 0x10, kBack = 0x20, kLB = 0x100, kRB = 0x200, kA = 0x1000, kB = 0x2000, kX = 0x4000, kY = 0x8000,
    kMenu = kStart | kBack,
    // Not in the game's buttons:
    kStickUp = 0x10000, kStickDown = 0x20000, kStickLeft = 0x40000, kStickRight = 0x80000, kLT = 0x100000, kRT = 0x200000,
};
constexpr uint8_t kPressed = 30;  // of 255: Microsoft's threshold for triggers

inline uint32_t buttons(const uint8_t* state) { return uint32_t(state[4]) << 8 | state[5]; }
inline void set_buttons(uint8_t* state, uint32_t to) { state[4] = uint8_t(to >> 8), state[5] = uint8_t(to); }
inline int axis(const uint8_t* state, int which) { return int16_t(state[8 + which * 2] << 8 | state[9 + which * 2]); }

inline uint32_t held(const uint8_t* state) {
    const int x = axis(state, 0), y = axis(state, 1);
    return buttons(state) | (y > 16000 ? kStickUp : 0) | (y < -16000 ? kStickDown : 0) | (x < -16000 ? kStickLeft : 0) | (x > 16000 ? kStickRight : 0) |
           (state[6] > kPressed ? kLT : 0) | (state[7] > kPressed ? kRT : 0);
}

inline void clear(uint8_t* state) { std::memset(state + 4, 0, 12); }

inline void instant_triggers(uint8_t* state) {
    for (int i = 6; i < 8; ++i) state[i] = state[i] > 8 ? 255 : 0;
}

// Budokai Tenkaichi 3: B guards, RB goes up and RT down. What this game has more goes on the left: LB transforms or switches, LT is
// for signature skills. X, Y and A are the same in both games.
inline void tenkaichi3(uint8_t* state) {
    const uint32_t was = buttons(state);
    const uint8_t left = state[6], right = state[7];
    uint32_t now = was & ~uint32_t(kB | kLB | kRB);
    if (was & kRB) now |= kLB;
    if (was & kLB) now |= was & kB;  // with the transform menu open the four buttons choose
    else if (was & kB) now |= kRB;
    if (left > kPressed) now |= kB;
    set_buttons(state, now);
    state[6] = right, state[7] = was & kLB ? 255 : 0;
}

}  // namespace pad
