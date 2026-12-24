// Bones that swing: tails and cloth of models from other games. sz_physics.json holds chains of bones with the numbers that Sparking! ZERO has for
// them, tail_physics.json asks for one of three tails that the original port knows. Both move by the steps of KawaiiPhysics, as in that game.
// Made from the original's reader; not tried with a real file, because none was at hand.
// shortcut: `rigs`, `wind`, `snake` and the original's extra steps for skirts are left out, until there is a file to see what they should look like.
#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "packed_file.h"

namespace rb2::modloader {

using Vec3 = std::array<float, 3>;
using Axes = std::array<Vec3, 3>;  // of a bone; places are rows, multiplied from the left as in the game
struct Placed {
    Axes axes{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
    Vec3 place{};
    bool operator==(const Placed&) const = default;
};

struct SwingLimit {
    enum Kind { kSphere, kCapsule, kPlane } kind = kSphere;
    std::string bone, only;  // the bone that it is on; the one bone that it stops, or all of them
    Vec3 a{}, b{};           // centre; the ends; or a place and the direction that is free
    float radius = 0;
    bool inside = false;  // keeps bones in, not out
};

// A bone and all below it. Lengths are in metres, angles in degrees.
struct SwingChain {
    enum Curve { kDamping, kStiffness, kRadius, kLimitAngle, kWorldPlace, kWorldTurn, kCurves };
    std::string root;
    std::vector<std::string> without{};  // bones below it that do not swing
    std::array<float, kCurves> base{.1f, .05f, .03f, 0, .8f, .8f};
    std::array<std::vector<float>, kCurves> curves{};  // from the root to the tip, times the base
    float tip = 0, jump = 3, turn = 10, strength = 1;  // length behind the last bone; what is more than this in one step is no movement
    bool by_number = false;                            // curves go by the number of the bone, plus `offset`, not by length
    int offset = 0, stopped_from = 0;                  // the first bone that limits stop
    Vec3 gravity{};
    std::vector<SwingLimit> limits{};
    std::string only;  // only bones whose names begin so
    bool tail = false;
};

struct SwingFile {
    std::vector<SwingChain> chains;
    std::vector<std::string> ignored{};  // what this port does not do, for the log
};

// Throw std::runtime_error, or what the reader of JSON throws.
SwingFile read_sz_physics(const Bytes& file);
SwingFile read_tail_physics(const Bytes& file);

struct SwingBone {
    std::string name;
    int parent = -1;   // an earlier bone
    float length = 0;  // to its parent
};

// One chain of one model in a fight.
class Swing {
public:
    Swing(const SwingChain& chain, const std::vector<SwingBone>& bones);
    bool empty() const { return nodes_.size() < 2; }
    // Takes the bones as the movement has them, in the space of the model, and where the model is. Always a sixtieth of a second.
    void step(const std::vector<Placed>& pose, Placed model);
    // Turns and moves the bones, given and left beside their parents.
    void apply(const std::vector<Placed>& pose, std::vector<Placed>& local) const;

private:
    struct Node {
        int bone = -1, parent = -1;  // the bone, or -1 behind the tip; a node, always an earlier one
        int children = 0, depth = 0;
        float length = 0;
        std::array<float, SwingChain::kCurves> values{};
        Vec3 now{}, before{}, pose{};
    };
    struct Limit {
        SwingLimit is;
        int on = -1, only = -1;
    };

    SwingChain chain_;
    std::vector<int> parents_;  // of the bones
    std::vector<Node> nodes_;
    std::vector<Limit> limits_;
    std::optional<Placed> model_;  // at the last step
};

// Bones beside their parents, in the space of the model.
std::vector<Placed> place_bones(const std::vector<Placed>& local, const std::vector<SwingBone>& bones);

}  // namespace rb2::modloader
