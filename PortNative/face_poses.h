// Faces of models that the original port's author converted from Xenoverse 2 (.xv2face): poses of the bones of the face, for each picture
// of the eyes and the mouth. Made from the original's reader; not tried with a real file.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "packed_file.h"

namespace rb2::modloader {

// Of a bone, from its parent: place (3), turn (4, a quaternion) and stretch (6, the upper half of a symmetric matrix).
using BonePose = std::array<float, 13>;
BonePose blend(const BonePose& from, const BonePose& to, float part);
std::array<float, 16> matrix(const BonePose& pose);  // for row vectors, as the game has them

struct FaceRegion {
    struct Bone {
        uint16_t bone;
        bool second;  // it takes the second pose of a picture
    };
    struct Picture {
        float number;  // from low to high
        std::array<uint16_t, 2> poses;
    };
    bool mouth = false;  // or the eyes
    std::vector<Bone> bones;
    std::vector<Picture> pictures;
};

struct FacePoses {
    std::vector<std::string> bones;
    std::vector<std::vector<BonePose>> poses;  // each has all the bones
    std::vector<FaceRegion> regions;

    // The poses of the region's bones for a picture; between two numbers, what lies between their poses.
    std::vector<BonePose> look(const FaceRegion& region, float picture) const;
};

FacePoses read_face_poses(const Bytes& file);  // throws std::runtime_error

}  // namespace rb2::modloader
