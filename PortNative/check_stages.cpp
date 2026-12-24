// check_stages MODLOADER [DISC] : prints the stages that mods add. DISC is a folder with files of the game's own archive of stages.
#include <cstdio>
#include <iterator>

#include "mod_file.h"
#include "stages.h"

using namespace rb2::modloader;

int main(int argc, char** argv) {
    std::vector<Diagnostic> diagnostics;
    DiscFile disc;
    if (argc > 2) disc = [&](const std::string& name) {
        std::istringstream stream = open_mod_file(std::filesystem::path(argv[2]) / name);
        return Bytes{std::istreambuf_iterator<char>(stream), {}};
    };
    for (const Stage& stage : find_stages(argv[1], diagnostics, disc))
        std::printf("%s like %u: %s %s %s\n", stage.name.c_str(), stage.base, stage.scene.string().c_str(), stage.indices.string().c_str(), stage.vertices.string().c_str()), stage.water ? std::printf("water %g %g %g\n", (*stage.water)[0], (*stage.water)[1], (*stage.water)[2]) : 0;
    for (const auto& d : diagnostics) std::printf("%s %s: %s\n", d.status.c_str(), d.mod.c_str(), d.message.c_str());
}
