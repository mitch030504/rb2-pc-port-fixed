#include <rex/app/title_app.h>
#include <rex/filesystem/mount.h>
#include <rex/kernel/recompiled_module.h>
#include <rex/kernel/title_paths.h>
#include <rex/platform/dynlib.h>
#include <rex/platform/process.h>
#include <rex/ppc/context.h>

#include <algorithm>
#include <cstdlib>

#include "game_code.h"
#include "hooks.h"
#include "mods.h"
#include "pc_menu.h"

// The game's translated code, from the library that the launcher builds from the player's disc.
static rex::kernel::RecompiledModule& LoadGameCode() {
    static rex::platform::DynamicLibrary library;
    static const GameCode* code;
    auto fail = [](const std::string& why) {
        rex::ShowMessageBox(rex::MessageType::kError, "The game is not ready to play: " + why + "\n\nOpen the launcher and choose your disc image, it then prepares the game.");
        std::exit(1);
    };
    if (!library.LoadNamed("rb2_game", rex::platform::SymbolResolution::kImmediate)) fail("its code was not built yet, or cannot be loaded. " + library.GetLastError());
    auto get = library.GetSymbol<GetGameCode*>("rb2_game_code");
    code = get ? get() : nullptr;
    if (!code || code->version != GameCode::kVersion || code->context_size != sizeof(PPCContext) || !InstallHooks(*code)) fail("its code was built by another version of the port.");
    rex::ppc::PPCImage image{
        .code_base = code->code_base, .code_size = code->code_size, .image_base = code->image_base, .image_size = code->image_size,
        .function_table_base = code->function_table_base,
        .func_mappings = static_cast<const PPCFuncMapping*>(code->func_mappings),
        .recompiled_code = [] { return std::span<const rex::u8>(code->code_begin, code->code_end); },
        .call_usage = static_cast<const rex::ppc::PPCCallUsage*>(code->call_usage),
    };
    std::copy_n(code->section_digest, image.section_digest.size(), image.section_digest.begin());
    static rex::kernel::RecompiledModule module("rb2", image);
    return module;
}

class Rb2App : public rex::app::TitleApp {
public:
    Rb2App() : TitleApp("rb2", LoadGameCode()) {}

protected:
    rex::Result<void> OnConfigure(rex::SettingsRegistry& settings) override {
        if (auto set = TitleApp::OnConfigure(settings); !set) return set;
#ifdef __linux__
        // On its own SDL prefers XWayland on some desktops. The player's settings still go before this.
        if (auto set = settings.SetText(rex::SettingLayer::kTitle, "ui.sdl.video_driver", "wayland,x11"); !set) return set;
#endif
        return RegisterPcSettings(settings);
    }

    rex::Result<void> OnInit() override {
        if (auto done = TitleApp::OnInit(); !done) return done;
        return AddPcMenu(*this);
    }

    // Mods are in the folder Modloader next to the program, as in the original port.
    rex::Result<std::shared_ptr<rex::filesystem::IFileSystemProvider>> CreateGameSource() override {
        auto& title = GetTitleRuntime();
        std::vector<rex::filesystem::MountSource> overlays;
        if (auto mods = FindMods(title.GetTitlePaths().game_root.Get(), root.Get() / "Modloader")) overlays.push_back({.path = {}, .provider = std::move(mods)});
        if (auto set = title.SetVFSOverlays(std::move(overlays)); !set) return std::unexpected(set.error());
        return nullptr;  // the game itself comes from title.game_root
    }
};

REX_TITLE_APP(Rb2App)
