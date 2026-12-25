#pragma once
// When the graphics card is too slow, some pictures are left out so that the game keeps its speed.
// shortcut: hardly more than every second picture, because the draw thread waits until the graphics card is done with the commands that it writes over.
// Below 30 pictures a second the game still gets slower; then the recording has to be left out too.
#include <algorithm>
#include <chrono>

class FrameSkip {
public:
    using Clock = std::chrono::steady_clock;
    // Before each picture: whether to leave it out. `busy`: the graphics card still works on the last one.
    bool leave_out(bool busy) {
        if (slow_ && !busy) --slow_;
        leaves_out_ = slow_ && busy && count_ < kInARow;
        if (slow_ && busy) slow_ = kCalm;
        count_ = leaves_out_ ? count_ + 1 : 0;
        return leaves_out_;
    }
    bool leaves_out() const { return leaves_out_; }
    // At the end of each tick of the game: how long one should take, and whether it had to wait for the graphics card.
    void tick(Clock::time_point now, Clock::duration period, bool waited) {
        due_ = waited || slow_ ? std::clamp(due_ + period, now - 4 * period, now) : now;
        if (waited && now - due_ > period) slow_ = kCalm;
    }
    // The earliest end of this tick. A shown picture only waits for the one before it, and after a left out one that is long done.
    Clock::time_point not_before(Clock::duration period) const { return slow_ ? due_ + period : Clock::time_point{}; }

private:
    static constexpr int kInARow = 5, kCalm = 120;  // ticks
    Clock::time_point due_{};
    int slow_ = 0, count_ = 0;
    bool leaves_out_ = false;
};
