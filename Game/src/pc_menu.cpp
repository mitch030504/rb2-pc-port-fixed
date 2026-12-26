#include "pc_menu.h"

#include <imgui.h>
#include <rex/gpu/graphics_system.h>
#include <rex/setting.h>
#include <rex/settings_registry.h>
#include <rex/ui/ui_system.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cfloat>
#include <memory>
#include <mutex>

#include "character_select.h"
#include "pad.h"
#include "photo_mode.h"

namespace {

class PcSettings final : public rex::SettingOwner {
public:
    PcSettings() : SettingOwner("rb2") {}
    REX_SETTING(std::string, control_style, "rb2", "Buttons in a fight: of this game, or laid out as in Budokai Tenkaichi 3", rex::Allowed("rb2", "bt3"));
    REX_SETTING(bool, instant_triggers, false, "A trigger counts as fully pressed as soon as it moves");
    REX_SETTING(bool, super_rise_assist, false, "Ascend and Descend together start a Super Rise");
    REX_SETTING(std::string, button_icons, "xbox", "Pictures of controller buttons, from the next start", rex::Allowed("xbox", "playstation"));
    REX_SETTING(i32, frame_rate, 60, "Pictures a second in fights and menus. 120 needs a strong graphics card", rex::Range{60, 120});
    REX_SETTING(bool, frame_skip, true, "Leaves out pictures when the graphics card is too slow, so that the game keeps its speed");
    REX_SETTING(bool, fsr, true, "Enlarges the picture to the window with AMD FSR 1, which keeps edges sharp");
    REX_SETTING(bool, three_quarters, false, "Draws three quarters of the size: 540p, or 1080p with a resolution scale of 2. From the next start");
    REX_SETTING(bool, sharper_image, false, "Without the slight blur of the picture and the outline around fighters");
    REX_SETTING(bool, soft_bloom, false, "Bright light glows less");
    REX_SETTING(bool, rising_rocks, false, "Stones and dust rise round a fighter who charges ki");
    REX_SETTING(bool, raging_rain, false, "Rain falls while a fighter is in Raging Soul");
    REX_SETTING(bool, planet_destruction, false, "An ultimate attack on a weakened opponent is seen from space");
    REX_SETTING(std::string, character_select, "rb2", "Character select screen: the game's, or a list with fighters in 3D", rex::Allowed("rb2", "zero", "rb1"));
    REX_SETTING(i32, select_stage, 0, "Stage of the Sparking! ZERO character select", rex::Range{0, 13});
    REX_SETTING(bool, select_stand, false, "Fighters stand at ease in the Sparking! ZERO character select");
    REX_SETTING(i32, tag_team, 1, "How many of a team fight at once in Team Battle. 1 is the game's own way, 4 is Battle Royale", rex::Range{1, 4});
    REX_SETTING(bool, online, false, "The game's online modes work between two PCs, in the menu Xbox LIVE");
    REX_SETTING(std::string, online_address, "", "Where a friend's match is looked for, as name or number, besides the own network");
    REX_SETTING(std::string, online_name, "Player", "Name in online modes, up to 15 letters");
    REX_SETTING(i32, online_port, 3074, "UDP port of online modes. Who creates a match opens it in the router", rex::Range{1024, 65535});
    REX_SETTING(bool, unlock_all, false, "Unlocks everything in the save file, the next time the game saves. Turns itself off then");
};

PcSettings pc;
rex::app::App* program;
std::atomic<int64_t> last_drawn;  // in milliseconds. The hotkey hides the menu without a word, so this tells whether it is open
std::array<std::atomic<uint32_t>, 4> pads;  // what is held on each controller, for the menu
std::array<uint32_t, 4> kept_back{};        // held when the menu closed: the game gets these only after they were released

int64_t now() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
bool menu_open() { return now() - last_drawn < 200; }

uint32_t held_by_all() {
    uint32_t held = 0;
    for (const auto& pad : pads) held |= pad.load(std::memory_order_relaxed);
    return held;
}

// What VSync, the frame rate and FSR mean for the SDK. The game waits for one refresh before each picture, so for two pictures a tick there have to be
// twice as many. Without VSync the SDK does not let it wait: fps120.cpp does.
void set_timing() {
    auto& picture = program->GetGraphics().GetSettings();
    // With VSync the SDK would rather tear than wait when the driver has no mailbox mode.
    (void)REX_SETTINGS().SetText(rex::SettingLayer::kTitle, "gpu.vulkan.allow_present_mode_immediate", picture.vsync.Get() ? "false" : "true");
    (void)picture.vblank_rate.Set(rex::SettingLayer::kTitle, pc.frame_rate.Get() == 120 ? 120. : 0.);
    (void)REX_SETTINGS().SetText(rex::SettingLayer::kTitle, "gpu.xenos.present_fsr", pc.fsr.Get() ? "true" : "false");  // see graphics/fsr
}

void save() {
    if (auto saved = rex::app::SaveSettings(); !saved) program->GetUI().ShowMessage(rex::MessageType::kWarning, "PC Settings", "The settings could not be saved: " + saved.error().message);
}

const char* button_name(char xbox) {
    if (!PlayStationIcons()) return xbox == 'A' ? "A" : xbox == 'B' ? "B" : xbox == 'X' ? "X" : "Y";
    return xbox == 'A' ? "Cross" : xbox == 'B' ? "Circle" : xbox == 'X' ? "Square" : "Triangle";
}

class PcMenu final : public rex::ui::DialogBase {
public:
    void OnShow() override { last_ = held_by_all(); }

    bool Draw(ImGuiIO& io) override {
        last_drawn = now();
        // The keyboard is in this too: the program makes a controller of it.
        const uint32_t held = held_by_all();
        pressed_ = held & ~last_, last_ = held;
        // A direction that is held goes on by itself.
        constexpr uint32_t kDirections = pad::kUp | pad::kDown | pad::kLeft | pad::kRight | pad::kStickUp | pad::kStickDown | pad::kStickLeft | pad::kStickRight;
        if (pressed_) repeat_ = last_drawn + 400;
        else if (held & kDirections && last_drawn >= repeat_) pressed_ = held & kDirections, repeat_ = last_drawn + 110;
        if (pressed(pad::kDown | pad::kStickDown)) ++row_;
        if (pressed(pad::kUp | pad::kStickUp)) --row_;
        row_ = (row_ + rows_) % rows_;

        const float unit = io.DisplaySize.y / 720;
        const std::pair<ImGuiCol, ImU32> colors[] = {
            {ImGuiCol_WindowBg, IM_COL32(24, 4, 4, 235)}, {ImGuiCol_Border, IM_COL32(190, 90, 50, 255)}, {ImGuiCol_Text, IM_COL32(255, 240, 230, 255)}, {ImGuiCol_TextDisabled, IM_COL32(200, 160, 145, 255)},
            {ImGuiCol_Separator, IM_COL32(190, 90, 50, 255)}, {ImGuiCol_Button, IM_COL32(80, 22, 14, 255)}, {ImGuiCol_ButtonHovered, IM_COL32(120, 38, 20, 255)}, {ImGuiCol_ButtonActive, IM_COL32(170, 60, 25, 255)}};
        for (const auto& [part, color] : colors) ImGui::PushStyleColor(part, color);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {24 * unit, 18 * unit});
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {8 * unit, 5 * unit});
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {8 * unit, 5 * unit});
        ImGui::PushFont(nullptr, 17 * unit / ImGui::GetStyle().FontScaleMain / ImGui::GetStyle().FontScaleDpi);
        ImGui::SetNextWindowPos({io.DisplaySize.x / 2, io.DisplaySize.y / 2}, ImGuiCond_Always, {.5f, .5f});
        ImGui::SetNextWindowSize({620 * unit, 0});
        ImGui::Begin("PC Settings", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoSavedSettings);
        rows();
        ImGui::End();
        ImGui::PopFont();
        ImGui::PopStyleVar(3);
        ImGui::PopStyleColor(int(std::size(colors)));
        return !pressed(pad::kB) && !(pressed(pad::kMenu) && (held & pad::kMenu) == pad::kMenu);
    }

private:
    uint32_t last_ = 0, pressed_ = 0;
    int row_ = 0, rows_ = 1, drawing_ = 0;
    int64_t repeat_ = 0;
    const char* help_ = "";

    bool pressed(uint32_t buttons) const { return pressed_ & buttons; }

    // A row with a choice: left and right, or A and the mouse for the next one.
    template <size_t N>
    int choice(const char* name, const char* help, const std::array<const char*, N>& names, int chosen) {
        const bool here = drawing_++ == row_;
        if (here) help_ = help;
        ImGui::AlignTextToFramePadding();
        if (here) ImGui::TextUnformatted(name); else ImGui::TextDisabled("%s", name);
        ImGui::SameLine(ImGui::GetContentRegionAvail().x * .5f);
        ImGui::PushID(name);
        if (here) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
        const bool clicked = ImGui::Button(names[size_t(chosen)], {-1, 0});
        if (here) ImGui::PopStyleColor();
        ImGui::PopID();
        if (clicked || (here && pressed(pad::kA | pad::kRight | pad::kStickRight))) ++chosen;
        if (here && pressed(pad::kLeft | pad::kStickLeft)) --chosen;
        return (chosen + int(N)) % int(N);
    }
    bool on_off(const char* name, const char* help, bool on) { return choice(name, help, std::array{"Off", "On"}, on); }

    template <typename Setting, typename Value>
    static void apply(Setting& setting, const Value& value) {
        if (setting.GetPending() == value || !setting.Set(rex::SettingLayer::kRuntime, value)) return;
        save();
    }

    void rows() {
        drawing_ = 0;
        auto& picture = program->GetGraphics().GetSettings();
        if (pressed(pad::kY)) {
            for (rex::SettingBase* setting : std::initializer_list<rex::SettingBase*>{&picture.anisotropic_override, &picture.resolution_scale_x, &picture.resolution_scale_y, &picture.vsync, &pc.three_quarters, &pc.frame_rate, &pc.fsr, &pc.sharper_image, &pc.soft_bloom, &pc.rising_rocks, &pc.raging_rain, &pc.planet_destruction, &pc.tag_team, &pc.online,
                                                                                     &pc.control_style, &pc.instant_triggers, &pc.super_rise_assist, &pc.button_icons}) (void)setting->Reset();
            set_timing();
            save();
        }
        ImGui::SeparatorText("PC Settings: display");
        const int filter = picture.anisotropic_override.Get();  // -1 the game's own, 1 to 5 for 1x to 16x
        apply(picture.anisotropic_override, std::array{-1, 2, 3, 4, 5}[size_t(choice("Texture filtering", "Keeps floors and walls sharp when seen at an angle. Costs little on any graphics card.", std::array{"Game default", "2x", "4x", "8x", "16x"}, filter < 2 ? 0 : filter - 1))]);
        // Times the 1280 x 720 the game draws, or three quarters of that. The launcher has it too.
        constexpr std::array<std::pair<int, bool>, 6> kSizes{{{1, true}, {1, false}, {2, true}, {2, false}, {3, false}, {4, false}}};
        const auto size = std::ranges::find(kSizes, std::pair{int(picture.resolution_scale_x.GetPending()), pc.three_quarters.Get()});
        const auto [scale, less] = kSizes[size_t(choice("Resolution (restart)", "The size of the picture the game draws. 540p helps weak graphics cards, the largest ones need a strong one. Counts from the next start.", std::array{"540p", "720p", "1080p", "1440p", "2160p", "2880p"}, size == kSizes.end() ? 1 : int(size - kSizes.begin())))];
        apply(picture.resolution_scale_x, scale);
        apply(picture.resolution_scale_y, scale);
        apply(pc.three_quarters, less);
        const int rate = choice("Frame rate", "120 needs a 120 Hz screen and a strong graphics card. If it is too slow, it falls back to 60.", std::array{"60", "120"}, pc.frame_rate.Get() == 120) ? 120 : 60;
        if (rate != pc.frame_rate.Get()) apply(pc.frame_rate, rate), set_timing();
        const bool fsr = on_off("Sharp enlarging (FSR)", "When the window is larger than the picture the game draws: keeps edges sharp instead of blurring them.", pc.fsr.Get());
        if (fsr != pc.fsr.Get()) apply(pc.fsr, fsr), set_timing();
        apply(pc.sharper_image, on_off("Sharper image", "Removes the slight blur of the whole picture, and the outline around fighters while effects are drawn.", pc.sharper_image.Get()));
        apply(pc.soft_bloom, choice("Bloom", "How strongly very bright things glow.", std::array{"Original", "Soft"}, pc.soft_bloom.Get()) == 1);
        const bool sync = on_off("VSync", "On: no torn pictures. Off: the shortest delay.", picture.vsync.Get());
        if (sync != picture.vsync.Get()) apply(picture.vsync, sync), set_timing();

        ImGui::SeparatorText("Effects");
        apply(pc.rising_rocks, on_off("Rising Rocks", "Stones and dust rise round a fighter who charges ki.", pc.rising_rocks.Get()));
        apply(pc.raging_rain, on_off("Raging Rain", "It rains while a fighter is in Raging Soul.", pc.raging_rain.Get()));
        apply(pc.planet_destruction, on_off("Planet Destruction", "An ultimate attack on an opponent with less than 45% health is seen from space. Always off online.", pc.planet_destruction.Get()));
        const std::string look = pc.character_select.Get();
        const char* const about = "Sparking! ZERO shows the fighters in 3D on a stage, with a list at the side. Online keeps the game's own.";
        if (!FirstGameItems()) apply(pc.character_select, std::string(choice("Character Select", about, std::array{"Raging Blast 2", "Sparking! ZERO"}, look == "zero") ? "zero" : "rb2"));
        else apply(pc.character_select, std::string(std::array{"rb2", "zero", "rb1"}[size_t(choice("Character Select", "Raging Blast 1 opens on the page with the characters of that game. Sparking! ZERO shows the fighters in 3D on a stage, with a list at the side.",
                                                                                                std::array{"Raging Blast 2", "Sparking! ZERO", "Raging Blast 1"}, look == "zero" ? 1 : look == "rb1" ? 2 : 0))]));
        apply(pc.tag_team, choice("Tag Team", "In Team Battle and Power Battle the whole team fights at once. Counts from the next fight, and only offline.", std::array{"Off", "2 against 2", "3 against 3", "Battle Royale"}, std::clamp(pc.tag_team.Get(), 1, 4) - 1) + 1);
        apply(pc.online, on_off("Online play (restart)", "The menu Xbox LIVE works between two PCs. Your name and a friend's address are set in the launcher.", pc.online.Get()));
        ImGui::SeparatorText("Controls");
        apply(pc.control_style, std::string(choice("Buttons in a fight", "Menus keep the game's buttons. For a layout of your own, use Options, Controller in the game's main menu.", std::array{"Raging Blast 2", "Budokai Tenkaichi 3"}, pc.control_style.Get() == "bt3") ? "bt3" : "rb2"));
        apply(pc.instant_triggers, on_off("Instant triggers", "A trigger counts as fully pressed as soon as it moves. Leave it off if your triggers do not return all the way.", pc.instant_triggers.Get()));
        apply(pc.super_rise_assist, on_off("Super Rise Assist", "Ascend and Descend together start a Super Rise, if you have the ki for it. Always off online.", pc.super_rise_assist.Get()));
        apply(pc.button_icons, std::string(choice("Button pictures (restart)", "Which controller's buttons the game shows. Counts from the next start.", std::array{"Xbox", "PlayStation"}, PlayStationIcons()) ? "playstation" : "xbox"));
        rows_ = drawing_;

        ImGui::Spacing();
        const float two_lines = ImGui::GetCursorPosY() + 2 * ImGui::GetTextLineHeightWithSpacing();
        ImGui::PushTextWrapPos(0);
        ImGui::TextDisabled("%s", help_);
        ImGui::PopTextWrapPos();
        ImGui::SetCursorPosY(two_lines);
        ImGui::Text("%s  Change     %s  Defaults     %s  Close", button_name('A'), button_name('Y'), button_name('B'));
    }
};

// What Map Select tells the list of songs, and when. The game's thread writes, the window's thread draws.
std::mutex songs_lock;
SongList songs;
int64_t songs_time;
std::atomic<bool> songs_shown;

class SongWindow final : public rex::ui::DialogBase {
public:
    void OnClose() override { songs_shown = false; }

    bool Draw(ImGuiIO& io) override {
        SongList list;
        {
            const std::lock_guard lock(songs_lock);
            if (now() - songs_time > 200) return false;
            list = songs;
        }
        const float unit = io.DisplaySize.y / 720, left = io.DisplaySize.x / 2 - (640 - list.right) * unit;
        ImDrawList& draw = *ImGui::GetBackgroundDrawList();
        ImFont* const font = ImGui::GetFont();
        const auto text = [&](float x, float y, float size, ImU32 color, const std::string& what) {
            draw.AddText(font, size * unit, {left + x * unit + unit, (y + 1) * unit}, IM_COL32_BLACK, what.c_str());
            draw.AddText(font, size * unit, {left + x * unit, y * unit}, color, what.c_str());
        };
        const auto box = [&](float x, float y, float width, float height, ImU32 color) { draw.AddRectFilled({left + x * unit, y * unit}, {left + (x + width) * unit, (y + height) * unit}, color); };
        constexpr ImU32 kGold = IM_COL32(255, 196, 40, 255), kWhite = IM_COL32(255, 255, 255, 255), kGrey = IM_COL32(190, 190, 200, 255);
        if (list.titles.empty()) return text(SongList::kHintX, SongList::kHintY, 18, kWhite, std::string(button_name('Y')) + "  All songs"), list.stages.empty() ? void() : text(SongList::kHintX, SongList::kHintY + 24, 18, kWhite, std::string(button_name('X')) + "  " + list.stages), true;

        const int count = int(list.titles.size()), first = std::clamp(list.row - SongList::kPage / 2, 0, std::max(0, count - SongList::kPage));
        box(300, 110, 680, 500, IM_COL32(0, 0, 0, 216));
        box(300, 110, 680, 1.5f, kGold);
        box(300, 608.5f, 680, 1.5f, kGold);
        text(324, 124, 26, kGold, list.heading);
        const std::string place = std::to_string(list.row + 1) + " / " + std::to_string(count);
        text(956 - font->CalcTextSizeA(20, FLT_MAX, 0, place.c_str()).x, 128, 20, kGrey, place);
        for (int i = 0; i < std::min(SongList::kPage, count); ++i) {
            const float y = 164 + 36 * float(i);
            if (first + i == list.row) box(312, y, 656, 34, IM_COL32(255, 196, 40, 90));
            text(332, y + 6, 22, first + i == list.row ? kWhite : kGrey, list.titles[size_t(first + i)]);
        }
        text(324, 574, 18, kGrey, std::string(button_name('A')) + "  Choose     " + button_name('B') + "  Back     Left / Right  Page");
        return true;
    }
};

std::mutex photo_lock;
PhotoMenu photo_menu;
int64_t photo_time;
std::atomic<bool> photo_shown;

class PhotoWindow final : public rex::ui::DialogBase {
public:
    void OnClose() override { photo_shown = false; }

    bool Draw(ImGuiIO& io) override {
        PhotoMenu menu;
        {
            const std::lock_guard lock(photo_lock);
            if (now() - photo_time > 200) return false;
            menu = photo_menu;
        }
        const float unit = io.DisplaySize.y / 720;
        ImDrawList& draw = *ImGui::GetBackgroundDrawList();
        const auto text = [&](float x, float y, float size, ImU32 color, const std::string& what) {
            draw.AddText(ImGui::GetFont(), size * unit, {(x + 1) * unit, (y + 1) * unit}, IM_COL32_BLACK, what.c_str());
            draw.AddText(ImGui::GetFont(), size * unit, {x * unit, y * unit}, color, what.c_str());
        };
        constexpr ImU32 kGold = IM_COL32(255, 196, 40, 255), kWhite = IM_COL32(255, 255, 255, 255);
        const float bottom = 80 + 28 * float(menu.rows.size());
        draw.AddRectFilled({40 * unit, 32 * unit}, {400 * unit, bottom * unit}, IM_COL32(0, 0, 0, 150));
        text(56, 42, 24, kGold, "Photo Mode");
        for (size_t i = 0; i < menu.rows.size(); ++i) {
            const ImU32 color = int(i) == menu.row ? kGold : kWhite;
            text(56, 76 + 28 * float(i), 19, color, menu.rows[i].first), text(226, 76 + 28 * float(i), 19, color, menu.rows[i].second);
        }
        draw.AddRectFilled({40 * unit, 636 * unit}, {1140 * unit, 696 * unit}, IM_COL32(0, 0, 0, 150));
        const auto name = [](char button) { return std::string(button_name(button)); };
        const std::string shoulders = PlayStationIcons() ? "L1 / R1" : "LB / RB", triggers = PlayStationIcons() ? "L2 / R2" : "LT / RT";
        text(56, 642, 18, kWhite, "D-pad  Change     " + name('A') + "  Default     " + name('X') + "  Next frame     " + name('Y') + "  Hide menu     " + name('B') + "  Exit");
        text(56, 668, 18, kWhite, std::string(menu.round ? "Left stick  Turn, distance     Right stick  Turn, tilt     " : "Left stick  Move     Right stick  Look     ") + triggers + "  Down, up     " + shoulders + "  Zoom");
        return true;
    }
};

std::mutex team_lock;
std::vector<TeamMember> team;
int64_t team_time;
std::atomic<bool> team_shown;

class TeamWindow final : public rex::ui::DialogBase {
public:
    void OnClose() override { team_shown = false; }

    bool Draw(ImGuiIO& io) override {
        const std::lock_guard lock(team_lock);
        if (now() - team_time > 200) return false;
        const float unit = io.DisplaySize.y / 720, size = 18 * unit;
        ImDrawList& draw = *ImGui::GetBackgroundDrawList();
        float y[2] = {40 * unit, 40 * unit};
        for (const auto& [name, health, right, chosen] : team) {
            const float width = 190 * unit, x = right ? io.DisplaySize.x - 270 * unit - width : 270 * unit, top = y[right], bar = top + 22 * unit, down = bar + 7 * unit;
            const float text = right ? x + width - ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, 0, name.c_str()).x : x;
            draw.AddText(ImGui::GetFont(), size, {text + unit, top + unit}, IM_COL32_BLACK, name.c_str());
            draw.AddText(ImGui::GetFont(), size, {text, top}, chosen ? IM_COL32(255, 196, 40, 255) : health > 0 ? IM_COL32_WHITE : IM_COL32(150, 150, 150, 255), name.c_str());
            draw.AddRectFilled({x - 2 * unit, bar - 2 * unit}, {x + width + 2 * unit, down + 2 * unit}, IM_COL32(0, 0, 0, 170));
            const float full = width * std::clamp(health, 0.f, 1.f);
            draw.AddRectFilled({right ? x + width - full : x, bar}, {right ? x + width : x + full, down}, health > .3f ? IM_COL32(110, 220, 60, 255) : IM_COL32(230, 60, 40, 255));
            y[right] += 42 * unit;
        }
        return true;
    }
};

std::unique_ptr<rex::ui::IDialog> make_team(rex::ui::IUISystem&) { return std::make_unique<TeamWindow>(); }
std::unique_ptr<rex::ui::IDialog> make_photo(rex::ui::IUISystem&) { return std::make_unique<PhotoWindow>(); }
std::unique_ptr<rex::ui::IDialog> make_menu(rex::ui::IUISystem&) { return std::make_unique<PcMenu>(); }
std::unique_ptr<rex::ui::IDialog> make_songs(rex::ui::IUISystem&) { return std::make_unique<SongWindow>(); }

}  // namespace

rex::Result<void> RegisterPcSettings(rex::SettingsRegistry& settings) { return settings.Register(pc); }

rex::Result<void> AddPcMenu(rex::app::App& app) {
    program = &app;
    set_timing();
    static constexpr rex::ui::OverlayConfig kOverlays[] = {{"pc_settings", {rex::VirtualKey::kF1}, make_menu}, {"songs", {}, make_songs}, {"photo", {}, make_photo}, {"team", {}, make_team}};
    return app.GetUI().AddOverlays(kOverlays);
}

void EditPad(uint32_t user, uint8_t* state, bool fight) {
    if (user >= pads.size()) return;
    if (!state) return pads[user].store(0, std::memory_order_relaxed), void(PhotoPad(user, nullptr, false));
    const uint32_t held = pad::held(state), before = pads[user].exchange(held, std::memory_order_relaxed);
    const bool open = !menu_open() && (held & pad::kMenu) == pad::kMenu && (before & pad::kMenu) != pad::kMenu;
    if (open) program->GetUI().PostTask([] { program->GetUI().ShowOverlay("pc_settings", true); });
    if (open || menu_open()) {
        kept_back[user] = held;
        PhotoPad(user, nullptr, false);
        return pad::clear(state);
    }
    kept_back[user] &= held;
    if (kept_back[user]) return PhotoPad(user, nullptr, false), pad::clear(state);
    if (PhotoPad(user, state, fight)) return;
    if (pc.instant_triggers.Get()) pad::instant_triggers(state);
    if (fight && pc.control_style.Get() == "bt3") pad::tenkaichi3(state);
}

void ShowSongs(SongList list) {
    {
        const std::lock_guard lock(songs_lock);
        songs = std::move(list), songs_time = now();
    }
    if (!songs_shown.exchange(true)) program->GetUI().PostTask([] { program->GetUI().ShowOverlay("songs", true); });
}

void ShowPhotoMenu(PhotoMenu menu) {
    {
        const std::lock_guard lock(photo_lock);
        photo_menu = std::move(menu), photo_time = now();
    }
    if (!photo_shown.exchange(true)) program->GetUI().PostTask([] { program->GetUI().ShowOverlay("photo", true); });
}

void ShowTeam(std::vector<TeamMember> members) {
    {
        const std::lock_guard lock(team_lock);
        team = std::move(members), team_time = now();
    }
    if (!team_shown.exchange(true)) program->GetUI().PostTask([] { program->GetUI().ShowOverlay("team", true); });
}

bool PlayStationIcons() { return pc.button_icons.Get() == "playstation"; }
bool SuperRiseAssist() { return pc.super_rise_assist.Get(); }
bool SoftBloom() { return pc.soft_bloom.Get(); }
bool ThreeQuarters() { return pc.three_quarters.Get(); }
bool SharperImage() { return pc.sharper_image.Get(); }
bool Online() { return pc.online.Get(); }
std::string OnlineAddress() { return pc.online_address.Get(); }
uint16_t OnlinePort() { return uint16_t(pc.online_port.Get()); }
void TellPlayer(const char* text) { program->GetUI().ShowMessage(rex::MessageType::kInfo, "Online play", text); }
std::string OnlineName() {  // the game's letters for it are only these
    std::string name = pc.online_name.Get();
    std::erase_if(name, [](char letter) { return letter < ' ' || letter > '~'; });
    return name.empty() ? "Player" : name.substr(0, 15);
}
bool RisingRocks() { return pc.rising_rocks.Get(); }
bool LeavesOutPictures() { return pc.frame_skip.Get(); }
bool Fps120() { return pc.frame_rate.Get() == 120; }
bool VSync() { return program->GetGraphics().GetSettings().vsync.Get(); }
bool RagingRain() { return pc.raging_rain.Get(); }
bool SparkingSelect() { return pc.character_select.Get() == "zero"; }
bool FirstGameSelect() { return pc.character_select.Get() == "rb1"; }
SelectView GetSelectView() { return {pc.select_stage.Get(), pc.select_stand.Get()}; }
void SetSelectView(SelectView view, bool keep) {
    (void)pc.select_stage.Set(rex::SettingLayer::kRuntime, view.stage), (void)pc.select_stand.Set(rex::SettingLayer::kRuntime, view.at_ease);
    if (keep) save();
}
bool PlanetDestruction() { return pc.planet_destruction.Get(); }
int TagTeam() { return pc.tag_team.Get() > 3 ? kRoyale : pc.tag_team.Get(); }
bool UnlockAll() { return pc.unlock_all.Get(); }
void UnlockedAll() {
    program->GetUI().PostTask([] {
        if (pc.unlock_all.Set(rex::SettingLayer::kRuntime, false)) (void)rex::app::SaveSettings();
    });
}
