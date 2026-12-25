// Bones that swing: tails and cloth of models from other games. sz_physics.json holds chains of bones with the numbers that Sparking! ZERO has for
// them, tail_physics.json asks for one of three tails that the original port knows. Both move by the steps of KawaiiPhysics, as in that game.
// Made from the original's reader; not tried with a real file, because none was at hand.
#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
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

// What holds for all chains of a file. Most of it keeps the legs inside of a skirt.
struct SwingRules {
    float margin = 0;                                 // makes bones wider that are neither cloth nor a tail, `margin_caps` says by how much at most
    std::map<std::string, float> radii, margin_caps;  // by bone; the first are the least that a bone is wide
    bool segments = false;                            // the middle between two such bones is kept out of the limits as well
    bool whole_thighs = false;                        // a limit along a thigh covers all of it, and stops cloth after the largest angle, not before it
    bool back_angle_after = false;                    // but not the back of a skirt
    int skirt_passes = 0;                             // how often cloth is kept out once more
    float ring_stretch = 0;                           // how far neighbours in a skirt may part, times their distance at rest
};

struct SwingWind {
    struct Curve {
        float key, length;  // for this speed and faster ones; seconds
        std::vector<float> samples;
    };
    float speed = 0, charge_speed = 0, scale = 1;
    bool snake = false;        // runs along the chain instead of moving all of it at once
    bool random_time = false;  // starts anywhere in it
    std::vector<Curve> curves;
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
    bool tail = false, cloth = false;
    std::optional<SwingWind> wind{};
    SwingRules rules{};
};

// Steps that turn helper bones by what others do, before anything swings. They work as in that game: centimetres, other axes, and bones with a
// turn (a quaternion), a place and a size, which are ten numbers.
struct BoneRig {
    using Transform = std::array<float, 10>;
    struct Bone {
        std::string name;
        int parent = -1;    // in this list
        Placed offset{};    // to the bone of the model
        Transform rest{0, 0, 0, 1, 0, 0, 0, 1, 1, 1};
    };
    std::vector<Bone> bones;
    std::vector<Transform> controls;
    std::vector<float> memory;  // what the steps begin with
    std::vector<std::vector<float>> steps;
};

struct SwingFile {
    std::vector<SwingChain> chains;
    std::vector<BoneRig> rigs{};
};

// Throw std::runtime_error, or what the reader of JSON throws.
SwingFile read_sz_physics(const Bytes& file);
SwingFile read_tail_physics(const Bytes& file);
// The tail that the original gives to a form without a file, or null.
const SwingChain* known_tail(uint32_t form);

struct SwingBone {
    std::string name;
    int parent = -1;  // an earlier bone
    Placed rest{};    // beside its parent
};

// What a model has of all files.
struct SwingParts {
    std::vector<const SwingChain*> chains;
    std::span<const BoneRig> rigs{};
    bool empty() const { return chains.empty() && rigs.empty(); }
};

// The chains of one model in a fight.
class Swings {
public:
    Swings() = default;
    Swings(const SwingParts& parts, std::vector<SwingBone> bones);
    size_t count() const { return chains_.size() + rigs_.size(); }  // of those whose bones the model has
    // Moves the bones, given and left beside their parents, always a sixtieth of a second. `model` says where the model is, or is null when no time has
    // passed; `action` is the number of what the fighter does, or -1.
    void move(std::vector<Placed>& local, const Placed* model, int action);

private:
    struct Node {
        int bone = -1, parent = -1;  // the bone, or -1 behind the tip; a node, always an earlier one
        int children = 0, depth = 0;
        float length = 0, part = 0;  // from the root, and of the whole chain
        bool back = false;           // of a skirt
        std::array<float, SwingChain::kCurves> values{};
        Vec3 now{}, before{}, pose{};
    };
    struct Limit {
        SwingLimit is;
        int on = -1, only = -1;       // bones
        Axes axes{};                  // how the bone is turned in this step
        std::array<Vec3, 2> places{};  // of the limit in this step; of a plane, the second is its direction
    };
    // On which side of a limit a bone of cloth is, seen from the bone of the limit.
    struct Side {
        Vec3 at{};
        bool known = false;
        int wrong = 0;  // for how many steps it has been on the other one
    };
    struct Chain {
        SwingChain is;
        std::vector<Node> nodes;
        std::vector<Limit> limits;
        std::vector<Side> sides;  // of each node with each limit
        float started = 0;        // the wind, in seconds
    };
    struct Rig {
        const BoneRig* is;
        std::vector<size_t> bones;  // of the model, for each of the rig
    };
    struct Neighbours {  // two bones of a skirt: chain and node of each
        size_t chain, node, other_chain, other_node;
        float rest;
    };
    void run(const Rig& rig, std::vector<Placed>& local) const;
    void cover_thighs();
    void find_neighbours();
    void hold_neighbours();
    static void keep_length(const std::vector<Node>& nodes, Node& node);
    static void keep_out(Chain& chain, size_t node, const Vec3& target);
    static void keep_middle_out(const Chain& chain, Node& node);
    static void remember_sides(Chain& chain, size_t node);
    float wind(const Chain& chain, const Node& node, int action) const;
    void step(Chain& chain, const std::vector<Placed>& pose, const Placed& model, int action);
    void apply(const Chain& chain, const std::vector<Placed>& pose, std::vector<Placed>& local) const;

    std::vector<SwingBone> bones_;
    std::vector<Rig> rigs_;
    std::vector<Chain> chains_;
    std::vector<Neighbours> neighbours_;
    std::optional<Placed> model_;  // at the last step
    std::optional<Vec3> body_;     // where the first bone of the model was then
    float time_ = 0;
    int action_ = -1, returning_ = 0;  // steps until skirts are back in the pose
};

// Bones beside their parents, in the space of the model.
std::vector<Placed> place_bones(const std::vector<Placed>& local, const std::vector<SwingBone>& bones);

}  // namespace rb2::modloader
