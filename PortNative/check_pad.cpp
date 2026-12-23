// Test of Game/src/pad.h: what the game gets to see of a controller.
#include "../Game/src/pad.h"

#include <cstdio>
#include <cstdlib>

static void check(bool good, const char* what) {
    if (!good) std::printf("WRONG: %s\n", what), std::exit(1);
}

struct State {
    uint8_t bytes[16]{};
    State(uint32_t buttons, uint8_t left, uint8_t right) { pad::set_buttons(bytes, buttons), bytes[6] = left, bytes[7] = right; }
    State& style() { return pad::tenkaichi3(bytes), *this; }
    bool is(uint32_t buttons, uint8_t left, uint8_t right) const { return pad::buttons(bytes) == buttons && bytes[6] == left && bytes[7] == right; }
};

int main() {
    using namespace pad;
    check(State(kA | kX | kY | kStart | kUp, 0, 0).style().is(kA | kX | kY | kStart | kUp, 0, 0), "the same in both games");
    check(State(kB, 0, 0).style().is(kRB, 0, 0), "B guards");
    check(State(kRB, 0, 0).style().is(kLB, 0, 0), "RB goes up");
    check(State(0, 0, 200).style().is(0, 200, 0), "RT goes down");
    check(State(0, 200, 0).style().is(kB, 0, 0), "LT is for signature skills");
    check(State(kLB, 0, 0).style().is(0, 0, 255), "LB transforms");
    check(State(kLB | kB, 0, 0).style().is(kB, 0, 255), "B chooses in the transform menu");

    State touched(0, 20, 5);
    instant_triggers(touched.bytes);
    check(touched.is(0, 255, 0), "instant triggers");

    State stick(kB, 0, 255);
    stick.bytes[8] = 0x80;                       // left stick: x = -32768
    stick.bytes[10] = 0x7F, stick.bytes[11] = 0xFF;  // y = 32767
    check(held(stick.bytes) == (kB | kRT | kStickLeft | kStickUp), "stick and trigger as buttons");
    clear(stick.bytes);
    check(held(stick.bytes) == 0, "nothing held after clear");
    std::puts("pad: as expected");
}
