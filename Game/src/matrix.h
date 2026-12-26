#pragma once
// The arithmetic behind the picture between two ticks (fps120.cpp). Matrices are for row vectors, as the game has them.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>

using Matrix = std::array<std::array<double, 4>, 4>;

inline Matrix operator*(const Matrix& a, const Matrix& b) {
    Matrix out{};
    for (int i = 0; i < 4; ++i)
        for (int k = 0; k < 4; ++k)
            for (int j = 0; j < 4; ++j) out[i][j] += a[i][k] * b[k][j];
    return out;
}

inline Matrix halfway(const Matrix& a, const Matrix& b) {
    Matrix out;
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) out[i][j] = (a[i][j] + b[i][j]) / 2;
    return out;
}

inline std::optional<Matrix> inverse(Matrix a) {
    Matrix out{};
    for (int i = 0; i < 4; ++i) out[i][i] = 1;
    for (int c = 0; c < 4; ++c) {
        int best = c;
        for (int r = c + 1; r < 4; ++r)
            if (std::abs(a[r][c]) > std::abs(a[best][c])) best = r;
        if (std::abs(a[best][c]) < 1e-12) return {};
        std::swap(a[c], a[best]), std::swap(out[c], out[best]);
        const double by = 1 / a[c][c];
        for (int j = 0; j < 4; ++j) a[c][j] *= by, out[c][j] *= by;
        for (int r = 0; r < 4; ++r)
            if (const double f = a[r][c]; r != c && f != 0)
                for (int j = 0; j < 4; ++j) a[r][j] -= f * a[c][j], out[r][j] -= f * out[c][j];
    }
    return out;
}

// Something that is drawn with a place of its own but is not one of the game's models, such as an energy ball. `like`: how it is drawn.
struct Loose {
    std::array<uint32_t, 3> like{};
    Matrix at{};
    bool taken = false, moved = false;
    Matrix half{};
};
// Nothing says which of the last tick is which of this one, so the nearest of the same kind is it. Too far is another one: that stays where it is.
inline void pair_up(std::span<Loose> now, std::span<Loose> last) {
    for (Loose& one : now) {
        Loose* best = nullptr;
        double nearest = 36;  // 6 m, as for models
        for (Loose& other : last) {
            if (other.taken || other.like != one.like) continue;
            double turned = 0, way = 0;
            for (int i = 0; i < 4; ++i)
                for (int j = 0; j < 3; ++j) (i < 3 ? turned : way) += (one.at[i][j] - other.at[i][j]) * (one.at[i][j] - other.at[i][j]);
            if (turned <= 1 && way + turned < nearest) nearest = way + turned, best = &other;
        }
        if (!best) continue;
        best->taken = true, one.moved = nearest > 0, one.half = halfway(one.at, best->at);
    }
}

// World to screen half way between two ticks, or nothing when the view is cut to another camera.
inline std::optional<Matrix> halfway_camera(const Matrix& now, const Matrix& last) {
    const auto back = inverse(now), back_last = inverse(last);
    if (!back || !back_last) return {};
    std::array<double, 3> eye, eye_last;
    double way = 0, same = 0, size = 0, size_last = 0;
    for (int i = 0; i < 3; ++i) {
        eye[i] = (*back)[2][i] / (*back)[2][3], eye_last[i] = (*back_last)[2][i] / (*back_last)[2][3];
        way += (eye[i] - eye_last[i]) * (eye[i] - eye_last[i]);
        same += now[i][3] * last[i][3], size += now[i][3] * now[i][3], size_last += last[i][3] * last[i][3];
    }
    if (same < .906 * std::sqrt(size * size_last) || way > 100) return {};  // turned by 25 degrees, or 10 m away
    // The eye goes straight. Half way between two matrices it would not, and what the camera follows would tremble.
    Matrix half = halfway(now, last);
    for (int j = 0; j < 4; ++j)
        for (int i = 0; i < 3; ++i) half[3][j] += (eye[i] * now[i][j] + eye_last[i] * last[i][j]) / 2 - (eye[i] + eye_last[i]) / 2 * half[i][j];
    return half;
}

// Four constants of a shader as object to world, if they are (object to world) x (the camera with this inverse), else nothing.
// The limit is near what floats allow. A white (1, 1, 1, 1) beside rows left from a camera is a point far away for the arithmetic, and moved like a matrix it tints the
// picture. It is told by its last two numbers: the lens makes them different in each direction of a real one.
inline std::optional<Matrix> object_to_world(const Matrix& constants, const Matrix& screen_to_world) {
    const Matrix world = constants * screen_to_world;
    if (std::abs(world[3][3] - 1) > 1e-3) return {};
    for (int i = 0; i < 3; ++i) {
        const auto& row = constants[i];
        if (std::abs(world[i][3]) > 2e-5 * std::max(std::abs(world[i][0]) + std::abs(world[i][1]) + std::abs(world[i][2]), 1e-3)) return {};
        if (row[2] == row[3] && std::abs(row[3]) > 1e-3 * (std::abs(row[0]) + std::abs(row[1]))) return {};
    }
    return world;
}
