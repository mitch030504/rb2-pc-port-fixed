// check_mod_file FILE...: says for each character.json or mod.toml "ok" or what is wrong with it.
#include <cstdio>

#include "character_config.h"
#include "mod_manifest.h"

int main(int argc, char** argv) {
    int bad = 0;
    for (int i = 1; i < argc; i++) {
        std::string text = "ok";
        try {
            if (std::filesystem::path(argv[i]).extension() == ".toml") rb2::modloader::read_mod_manifest(argv[i]);
            else rb2::modloader::read_character_config(argv[i]);
        } catch (const std::exception& error) {
            text = error.what();
            bad = 1;
        }
        std::printf("%s\t%s\n", argv[i], text.c_str());
    }
    return bad;
}
