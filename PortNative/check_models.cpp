// check_models MODLOADER [CHARACTER_COSTUME...] : prints what lies beside models from other games, and which face these get, such as 304_D_2p.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string_view>

#include "model_files.h"

using namespace rb2::modloader;

int main(int argc, char** argv) {
    try {
        std::printf("shaders: %zu bytes\n", read_first_game_shaders(argv[1]).size());
    } catch (const std::exception& error) {
        std::puts(error.what());
    }
    std::vector<Diagnostic> diagnostics;
    const ModelFiles files = find_model_files(argv[1], diagnostics);
    for (const ModelFace& face : files.faces) {
        std::printf("face %s\n", face.file.filename().string().c_str());
        for (const FaceRegion& region : face.poses.regions)
            for (const float picture : {-1.f, 0.f, 1.f, 2.5f, 9.f}) {
                const auto poses = face.poses.look(region, picture);
                for (size_t i = 0; i < poses.size(); ++i) {
                    std::printf("%s %g %s:", region.mouth ? "mouth" : "eye", picture, face.poses.bones[region.bones[i].bone].c_str());
                    for (const float number : matrix(poses[i])) std::printf(" %g", std::round(number * 1000) / 1000 + 0.);
                    std::puts("");
                }
            }
    }
    for (int i = 2; i < argc; ++i) {
        const std::string_view name = argv[i];
        const ModelFace* face = files.face({}, uint32_t(std::atoi(argv[i])), uint32_t(std::atoi(argv[i] + name.rfind('_') + 1)), name.contains("_D_"));
        std::printf("%s: %s\n", argv[i], face ? face->file.filename().string().c_str() : "none");
    }
    for (const auto& d : diagnostics) std::printf("%s %s: %s\n", d.status.c_str(), d.mod.c_str(), d.message.c_str());
}
