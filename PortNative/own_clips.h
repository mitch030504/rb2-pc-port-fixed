// Animations that a model from another game brings along (.xv2anim beside an .xv2char, or in an .szchar): each is played while the game plays the one
// of its own that it is named after.
#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "other_model.h"

namespace rb2::modloader {

struct OwnClips {
    struct Rest {  // of a bone beside its parent
        Vec place{};
        std::array<float, 4> turn{0, 0, 0, 1};
        Vec size{1, 1, 1};
    };
    struct Bone {
        uint32_t parent = kNoBone, node = kNoBone;  // `node`: the game's bone that it moves
        Rest rest;
        Matrix before{}, after{};  // the game's bone is at before * bone * after in the model
    };
    struct Key {
        float frame;
        std::array<float, 4> value;
    };
    struct Track {
        uint32_t bone = 0;
        enum Kind { kPlace, kTurn, kSize } kind = kPlace;
        std::vector<Key> keys;
    };
    struct Clip {
        std::string name;  // of the game's animation, without "anim_" and ".mb"; perhaps only its end
        enum { kRound = 0, kStretched = 1, kOnce = 2 };
        uint32_t mode = kStretched;
        float frames = 1;
        std::vector<Track> tracks;
    };
    std::vector<Bone> bones;
    std::vector<Clip> clips;

    // For an animation as the game calls it, such as anim_BTL_CMN_run.mb.
    const Clip* find(std::string_view name) const;
    // Where the game's bones are in the model at a frame of the game's animation, which has `frames`. Bones that the file does not move have none.
    std::vector<std::optional<Matrix>> pose(const Clip& clip, float frame, float frames, size_t nodes) const;
};

// They throw std::runtime_error.
OwnClips read_xv2_clips(const Bytes& animations, const Bytes& model);
OwnClips read_sz_clips(const Bytes& model);

}  // namespace rb2::modloader
