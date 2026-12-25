// The way of a camera through space, for Planet Destruction: an animation in the game's own form (.spa) with the bones "|camera1" and "UTILITY".
#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace rb2::modloader {

class SpacePath {
public:
    using Point = std::array<float, 3>;
    explicit SpacePath(std::span<const uint8_t> file);  // throws std::runtime_error

    struct Pose {
        Point eye, forward, up;
        float angle;  // of the view from left to right, in radians
    };
    Pose at(float tick) const;
    // Where the attack comes from or explodes, and where a beam goes.
    Point origin() const { return places_[1].front().value; }
    Point direction(float tick) const;

private:
    template <size_t kNumbers>
    struct Key {
        float tick;
        std::array<float, kNumbers> value;
    };
    std::array<std::vector<Key<3>>, 2> places_;  // of the camera and of the attack
    std::array<std::vector<Key<4>>, 2> turns_;
    std::vector<Key<1>> angles_;

    template <size_t kNumbers>
    static std::array<float, kNumbers> between(const std::vector<Key<kNumbers>>& keys, float tick);
};

}  // namespace rb2::modloader
