// Checks the arithmetic of the picture between two ticks: check_fps120
#include <cassert>
#include <cstdio>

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
    std::puts("fps120: ok");
}
