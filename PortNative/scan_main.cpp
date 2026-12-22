// scan_mods GAME_FOLDER: lists the usable mod folders and what is wrong with the others.
#include <cstdio>

#include "character_registry.h"

int main(int argc, char** argv) {
    if (argc != 2) return std::fprintf(stderr, "usage: scan_mods GAME_FOLDER\n"), 2;
    const std::filesystem::path modloader = std::filesystem::path(argv[1]) / "Modloader";
    const auto found = rb2::modloader::scan_mod_folders(modloader);
    const auto registry = rb2::modloader::register_characters(found.mods);
    auto text = [&](const std::filesystem::path& path) {
        auto name = path.lexically_relative(modloader).generic_u8string();
        return std::string(name.begin(), name.end());
    };
    for (const auto& d : found.diagnostics) std::printf("status=%s mod=%s message=\"%s\" path=\"%s\"\n", d.status.c_str(), d.mod.c_str(), d.message.c_str(), text(d.path).c_str());
    for (const auto& d : registry.diagnostics) std::printf("status=%s mod=%s message=\"%s\"\n", d.status.c_str(), d.mod.c_str(), d.message.c_str());
    std::printf("status=startup_summary message=\"active_overrides=%zu pending_addons=%zu pending_transformations=%zu pending_costumes=%zu\"\n", found.replacements.size(), registry.added.size(), registry.transformations.size(), registry.costumes.size());
    for (const auto& mod : found.mods) std::printf("accepted %s: %s\n", mod.manifest.id.c_str(), text(mod.folder).c_str());
}
