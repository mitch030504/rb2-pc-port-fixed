// Files that lie beside the models of characters which the original port's author converted from other games: "chara_304_1p.xv2face"
// belongs to the model chara_304_1p, "chara_304_D_1p" is the one with torn clothes. The original finds them by these names alone.
#pragma once
#include <filesystem>
#include <functional>
#include <list>
#include <set>
#include <string_view>
#include <vector>

#include "character_folders.h"
#include "face_poses.h"
#include "face_shapes.h"
#include "own_clips.h"
#include "packed_file.h"
#include "spring_bones.h"

namespace rb2::modloader {

struct ModelName {
    std::filesystem::path file;
    uint32_t character = 0;  // the mod's own number, or the base game's
    uint32_t costume = 0;    // from 1 up; 0 for all
    bool damaged = false;
};
struct ModelFace : ModelName {
    FacePoses poses;
};

struct ModelShapes : ModelName {
    FaceShapes shapes;
};

struct ModelSwings : ModelName {  // for all costumes
    SwingFile swings;
};

struct ModelFiles {
    std::list<ModelFace> faces;
    std::list<ModelShapes> shapes;  // .szface
    std::vector<ModelName> models;  // .szchar, .szshade, .xv2char, .utfur: a model uses the first of these
    std::vector<ModelName> clips;   // .xv2anim
    std::vector<ModelName> without_glow;  // costume_glow.json
    std::vector<ModelSwings> swinging, tails;  // sz_physics.json, tail_physics.json

    bool glows(const std::filesystem::path& folder, uint32_t character, uint32_t costume) const;  // `folder` as below
    // The bones that swing. tail_physics.json counts only without a tail in sz_physics.json, and a tail that some forms have anyway only without both.
    SwingParts swings(const std::filesystem::path& folder, uint32_t character) const;

    // The face of a character's costume (from 1 up). Without one of its own it is that of the clothes when whole, then of another costume.
    // `folder` is the mod's; empty for a character of the base game, whose costumes may come from any mod.
    const ModelFace* face(const std::filesystem::path& folder, uint32_t character, uint32_t costume, bool damaged) const;
    // The file that has the look of a costume, and the one with its own animations: an .xv2anim beside an .xv2char, or the .szchar.
    const ModelName* model_of(const std::filesystem::path& folder, uint32_t character, uint32_t costume, bool damaged, const std::set<const ModelName*>& without = {}) const;
    const ModelName* clips_of(const std::filesystem::path& folder, uint32_t character, uint32_t costume, bool damaged) const;
    // The same for .szface, but never of another costume, whose vertices are others.
    const ModelShapes* shapes_of(const std::filesystem::path& folder, uint32_t character, uint32_t costume, bool damaged) const;
};

// Reads what clips_of() gives. Throws std::runtime_error.
OwnClips read_own_clips(const ModelName& clips);

// The shaders of Raging Blast 1's characters from the player's own copy of that game: db_character_shader_x360.spr out of db_font_pad_PS3_s.zpak,
// in content/rb1/shaders or Modloader/Shaders/RB1. Empty without that file. Throws std::runtime_error if it is something else.
Bytes read_first_game_shaders(const std::filesystem::path& modloader);

// Each file of these kinds that is not used gets a diagnostic, with its path from the folder Characters as the mod's name.
ModelFiles find_model_files(const std::filesystem::path& modloader, std::vector<Diagnostic>& diagnostics);

// Turns every one of `models` into a model of the game in `cache`, and lets the mod with the model that it goes with use that one instead. Without such
// a mod it is the game's own character: `names` are the names of the game's files, a line each, and `read` gives one by its number.
void use_other_models(const ModelFiles& files, ModFolders& mods, std::string_view names, const std::function<Bytes(uint32_t number)>& read, const std::filesystem::path& cache,
                      std::vector<Diagnostic>& diagnostics);

}  // namespace rb2::modloader
