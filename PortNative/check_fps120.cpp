// Checks the arithmetic of the picture between two ticks: check_fps120
#include <cassert>
#include <cstdio>

#include "../Game/src/frame_skip.h"
#include "../Game/src/matrix.h"

// A fight's camera: at x, turned, as the floats that the game sends.
static Matrix camera(double x, double angle) {
    const double c = std::cos(angle), s = std::sin(angle);
    const Matrix turned{{{c, 0, s, 0}, {0, 1, 0, 0}, {-s, 0, c, 0}, {-x * c, -2, -x * s, 1}}}, lens{{{1.7320509, 0, 0, 0}, {0, 3.0792017, 0, 0}, {0, 0, 1.0001, 1}, {0, 0, -0.50005, 0}}};
    Matrix out = turned * lens;
    for (auto& row : out)
        for (double& value : row) value = float(value);
    return out;
}

int main() {
    const Matrix now = camera(3, .5), last = camera(1, .4), back = *inverse(now);
    const Matrix object{{{0, 2, 0, 0}, {-2, 0, 0, 0}, {0, 0, 2, 0}, {40, 5, -60, 1}}};
    Matrix sent = object * now;
    for (auto& row : sent)
        for (double& value : row) value = float(value);
    const auto world = object_to_world(sent, back);
    assert(world);
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) assert(std::abs((*world)[i][j] - object[i][j]) < 1e-3);
    // A colour in front of the camera's other rows is not a matrix.
    for (const double scale : {1., 1000.})
        for (int row = 0; row < 3; ++row) {
            Matrix colour = Matrix{{{scale, 0, 0, 0}, {0, scale, 0, 0}, {0, 0, scale, 0}, {0, 0, 0, 1}}} * now;
            assert(object_to_world(colour, back));
            colour[row] = {1, 1, 1, 1};
            assert(!object_to_world(colour, back));
        }

    const auto half = halfway_camera(now, last);
    assert(half);
    const Matrix seen = *inverse(*half);
    assert(std::abs(seen[2][0] / seen[2][3] - 2) < 1e-3 && std::abs(seen[2][1] / seen[2][3] - 2) < 1e-3);  // the eye is in the middle
    assert(!halfway_camera(now, camera(3, 1.2)) && !halfway_camera(now, camera(14, .5)));                  // cuts
    // Two energy balls of a kind fly on, one of another kind starts, one is far from all.
    const auto ball = [](uint32_t kind, double x) { return Loose{{kind}, {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {x, 0, 0, 1}}}}; };
    std::array balls{ball(1, 12), ball(1, 2), ball(2, 2), ball(1, 90)};
    std::array before{ball(1, 0), ball(1, 10)};
    pair_up(balls, before);
    assert(balls[0].moved && balls[0].half[3][0] == 11 && balls[1].moved && balls[1].half[3][0] == 1 && !balls[2].moved && !balls[3].moved);

    // Ten seconds of the game on graphics cards that need so many ms for a picture. Everything else takes 5 ms.
    const auto play = [](int64_t picture, bool on) {
        using namespace std::chrono;
        constexpr nanoseconds kTick{16'666'667};
        FrameSkip skip;
        FrameSkip::Clock::time_point now{hours(1)}, done = now;  // done: when the last picture is seen, for which the game waits before it shows one more
        const auto start = now;
        int drawn = 0;
        for (int i = 0; i < 600; ++i) {
            if (skip.leave_out(on && done > now)) {
                now = std::max(now + milliseconds(5), skip.not_before(kTick)), skip.tick(now, kTick, false);
                continue;
            }
            const bool waits = on && done > now;
            now = std::max({now + milliseconds(5), done, skip.not_before(kTick)});
            done = FrameSkip::Clock::time_point((now + milliseconds(picture)).time_since_epoch() / kTick * kTick + kTick), ++drawn;
            skip.tick(now, kTick, waits);
        }
        return std::pair(duration<double>(now - start).count(), drawn);
    };
    assert(play(10, true).second == 600);
    for (const int64_t picture : {25, 50, 80}) assert(play(picture, true).first < 10.3 && play(picture, true).first > 9.7 && play(picture, false).first > .59 * double(picture) && play(picture, true).second >= 100);
    assert(play(300, true).second >= 100);  // at least every sixth
    std::puts("fps120: ok");
}
