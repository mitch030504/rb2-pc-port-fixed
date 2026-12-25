// Faces of models that the original port's author converted from Sparking! ZERO (.szface): shapes, each of which moves some vertices. They show for
// a picture of the eyes or the mouth, or when bones of the face turn; in an intro a track can play them. Made from the original's reader; not
// tried with a real file.
#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "packed_file.h"
#include "spring_bones.h"

namespace rb2::modloader {

struct FaceShapes {
    static constexpr uint16_t kNone = 0xFFFF;
    struct Measure {  // how far a bone is from its rest, seen from another bone
        uint16_t bone, beside;
        Placed rest;
    };
    struct Rule {  // a shape that follows one or two measures
        enum How : uint8_t { kFirst, kLesser, kDifference };
        uint16_t shape;
        uint8_t how, kind;  // of the measure: angle, down, up
        std::array<uint16_t, 2> measures;
        std::array<float, 2> full;  // where it shows completely
    };
    struct Move {
        uint32_t vertex;
        uint16_t shape;
        Vec3 by;
    };
    struct Vertices {  // places in the model's file of vertices
        uint32_t at, count, stride;
        std::vector<Move> moves;  // by vertex
    };
    struct EyePicture {  // vertices whose place in the picture moves with the eyes
        uint32_t at, count, stride;
        bool second, clamped;
        std::array<float, 2> centre;
    };
    struct Eyes {
        uint16_t shape;
        std::array<float, 4> lids{};  // upper and lower: open, then closed
    };
    struct Mouth {
        uint16_t shape;
        float middle = 0, width = 0;                        // of the measure of the lips
        std::array<uint16_t, 2> between{kNone, kNone};      // the shapes at the middle and at the width
    };

    struct Track {  // for an intro, a frame for each step
        uint32_t id, frames;
        std::vector<uint16_t> shapes;
        std::vector<float> weights;              // of these shapes, by frame
        std::vector<std::array<float, 6>> looks;  // instead of the ones below, or none
    };
    struct Follow {  // the eyes move with two bones and look at the opponent
        std::array<uint16_t, 2> measures;
        float reach;  // from the bone to the front of the eye
        std::array<float, 8> to_picture;
        uint32_t head;
        Axes axes;  // of the head's own look, in columns: to a side, up, ahead
        float amount, roll;
        std::array<float, 2> most;  // degrees
    };
    struct Play {  // what goes on from step to step
        int track = -1;
        uint32_t frame = 0;
        std::array<float, 2> turned{};  // the eyes, from -1 to 1
    };

    size_t count = 0;
    std::vector<Measure> measures;
    std::vector<Rule> rules;
    std::vector<Vertices> vertices;
    std::vector<Eyes> eyes;
    std::vector<Mouth> mouths;
    uint16_t blink = kNone, lips = kNone;  // a shape, a measure
    std::array<uint16_t, 2> lids{};        // measures
    std::vector<EyePicture> eye_pictures;
    std::vector<std::array<float, 6>> looks;  // for each mouth of each eyes: stretch, then how far the two kinds of eye pictures move
    std::optional<Follow> follow;
    std::vector<Track> tracks;

    // How much each shape shows. `bones`: in the space of the model; `kept`: from the last step of the game, empty at first.
    std::vector<float> show(std::span<const Placed> bones, uint32_t eye, uint32_t mouth, std::vector<float>& kept, const Play& play) const;
    // Where the eyes look, like one of `looks`; `at` is the opponent's head, if there is one. `bones` are in the space of `model`.
    std::array<float, 6> look(std::span<const Placed> bones, uint32_t eye, uint32_t mouth, Play& play, const std::optional<Vec3>& at) const;
    // Where a place in the picture goes.
    static std::array<float, 2> look_at(const EyePicture& picture, const std::array<float, 6>& look, std::array<float, 2> from);
};

FaceShapes read_face_shapes(const Bytes& file);  // throws std::runtime_error

}  // namespace rb2::modloader
