#include <rex/app/title_app.h>
#include <rex/filesystem/mount.h>
#include <rex/kernel/title_paths.h>

#include "generated/default/rb2_init.h"
#include "mods.h"

class Rb2App : public rex::app::TitleApp {
public:
    Rb2App() : TitleApp("rb2", GetRecompiledModule()) {}

protected:
#ifdef __linux__
    // On its own SDL prefers XWayland on some desktops. The player's settings still go before this.
    rex::Result<void> OnConfigure(rex::SettingsRegistry& settings) override {
        if (auto set = TitleApp::OnConfigure(settings); !set) return set;
        return settings.SetText(rex::SettingLayer::kTitle, "ui.sdl.video_driver", "wayland,x11");
    }
#endif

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
