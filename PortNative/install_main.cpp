// rb2mod_install GAME_FOLDER: does what the game does with .rb2mod files at its start, without the game.
#include <cstdio>

#include "rb2mod_install.h"

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fprintf(stderr, "Usage: rb2mod_install GAME_FOLDER\n");
        return 2;
    }
    const auto modloader = std::filesystem::absolute(argv[1]) / "Modloader";
    if (!std::filesystem::is_directory(modloader)) {
        std::fprintf(stderr, "There is no Modloader folder in %s\n", argv[1]);
        return 2;
    }
    const auto c = rb2::modloader::install_rb2mods(modloader);
    if (c.mods) std::printf("  .rb2mod files: %zu found, %zu unpacked, %zu up to date, %zu rejected, %zu removed; %zu character package(s) loaded, "
                "%zu replaced by installed folders (Modloader/Cache/Logs/rb2mod.log)\n",
                c.mods, c.unpacked, c.reused, c.rejected, c.removed, c.packages, c.replaced);
    std::printf("  Raging Blast 1 characters: %zu (content/rb1/characters)\n", c.rb1_characters);
    return c.rejected != 0;
}
