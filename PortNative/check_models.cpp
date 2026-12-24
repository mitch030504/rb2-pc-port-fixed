// check_models MODLOADER [CHARACTER_COSTUME...] : prints what lies beside models from other games, and which face these get, such as 304_D_2p.
// check_models convert XV2CHAR SPR IORAM VRAM : writes the converted model over the last three.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string_view>

#include "model_files.h"
#include "xv2_model.h"

using namespace rb2::modloader;

static Bytes read_all(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

static int convert(char** files) try {
    Bytes data[4];
    for (int i = 0; i < 4; ++i) data[i] = read_all(files[i]);
    for (const std::string& lost : convert_xv2_model(data[0], data[1], data[2], data[3])) std::puts(lost.c_str());
    for (int i = 1; i < 4; ++i) std::ofstream(files[i], std::ios::binary).write(reinterpret_cast<const char*>(data[i].data()), std::streamsize(data[i].size()));
    return 0;
} catch (const std::runtime_error& error) {
    std::puts(error.what());
    return 1;
}

int main(int argc, char** argv) {
    if (argc == 6 && std::string_view(argv[1]) == "convert") return convert(argv + 2);
    try {
        std::printf("shaders: %zu bytes\n", read_first_game_shaders(argv[1]).size());
    } catch (const std::exception& error) {
        std::puts(error.what());
    }
    std::vector<Diagnostic> diagnostics;
    const ModelFiles files = find_model_files(argv[1], diagnostics);
    // The three files of a character of the game, here in the folder "game" and called 0, 1 and 2.
    ModFolders mods = scan_mod_folders(argv[1]);
    use_other_models(files, mods, "012_x_0_1p_PS3_i.zpak\n012_x_0_1p_PS3_s.zpak\n012_x_0_1p_PS3_v.zpak\n", [&](uint32_t number) { return read_all(std::filesystem::path(argv[1]) / "game" / std::to_string(number)); },
                     std::filesystem::path(argv[1]) / "Cache" / "Xv2Models", diagnostics);
    for (const auto& [name, file] : mods.replacements) std::printf("game's %s: %s\n", name.c_str(), file.path.filename().string().c_str());
    for (const AcceptedMod& mod : mods.mods)
        for (const LocalArchive& archive : mod.archives.archives) std::printf("mod's %u%s: %s\n", archive.name.number, archive.name.damaged ? " torn" : "", archive.path.filename().string().c_str());
    for (const ModelName& name : files.without_glow) std::printf("no glow: %u_%up\n", name.character, name.costume);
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
