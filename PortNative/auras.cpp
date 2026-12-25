#include "auras.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

#include "asset_name.h"
#include "mod_file.h"
#include "paths.h"
#include "third_party/nlohmann/json.hpp"

namespace rb2::modloader {
namespace {

namespace fs = std::filesystem;
using nlohmann::json;

constexpr std::pair<const char*, float Aura::*> kNumbers[] = {
    {"Width", &Aura::width}, {"Height", &Aura::height}, {"Reach", &Aura::reach}, {"Density", &Aura::density}, {"Opacity", &Aura::opacity},
    {"Fill", &Aura::fill}, {"EdgeLight", &Aura::edge_light}, {"Saturation", &Aura::saturation}, {"Tips", &Aura::tips}, {"TipCount", &Aura::tip_count},
    {"TipVariety", &Aura::tip_variety}, {"Ragged", &Aura::ragged}, {"Rise", &Aura::rise}, {"OutlineSize", &Aura::outline_size}, {"Speed", &Aura::speed},
    {"Flicker", &Aura::flicker}, {"Pulse", &Aura::pulse}, {"PulseSpeed", &Aura::pulse_speed}, {"Trail", &Aura::trail}, {"FrontFlames", &Aura::front},
    {"ChargeSpikes", &Aura::charge_spikes}, {"ChargeCount", &Aura::charge_count}, {"ChargeLength", &Aura::charge_length}, {"ChargeSize", &Aura::charge_size},
    {"ChargeSpeed", &Aura::charge_speed}, {"ChargePulse", &Aura::charge_pulse}, {"DashSpikes", &Aura::dash_spikes}, {"DashCount", &Aura::dash_count},
    {"DashLength", &Aura::dash_length}, {"DashSize", &Aura::dash_size}, {"DashSpeed", &Aura::dash_speed}, {"DashTail", &Aura::dash_tail},
    {"OffKi", &Aura::off}, {"LowKiAura", &Aura::low_aura}, {"LowKiSize", &Aura::low_size}, {"MidKiSize", &Aura::mid_size}, {"HighKiSize", &Aura::high_size},
    {"CalmSize", &Aura::calm_size}, {"CalmLight", &Aura::calm_light}, {"MoveSize", &Aura::move_size}, {"StandSize", &Aura::stand_size},
    {"OuterGlow", &Aura::outer_glow}, {"OuterGlowSize", &Aura::outer_glow_size}, {"Glow", &Aura::glow}, {"GroundLight", &Aura::ground_light},
    {"Lightning", &Aura::lightning}, {"BoltSize", &Aura::bolt_size}, {"BoltSpread", &Aura::bolt_spread}, {"BoltTime", &Aura::bolt_time},
    {"Sparks", &Aura::sparks}, {"Motes", &Aura::motes}, {"MoteSize", &Aura::mote_size},
    {"ReachWithKi", &Aura::reach_with_ki}, {"InnerSize", &Aura::inner_size}, {"InnerLight", &Aura::inner_light}, {"TipCurve", &Aura::tip_curve},
    {"TipClimb", &Aura::tip_climb}, {"TipBreak", &Aura::tip_break}, {"Whip", &Aura::whip}, {"WhipSpeed", &Aura::whip_speed}, {"HeldFrames", &Aura::held},
    {"Contrast", &Aura::contrast}, {"Chaos", &Aura::chaos}, {"KiHeight", &Aura::ki_height}, {"KiWaves", &Aura::ki_waves}, {"KiSpeed", &Aura::ki_speed},
    {"KiOpacity", &Aura::ki_opacity}, {"KiLight", &Aura::ki_light}, {"KiEdgeLight", &Aura::ki_edge_light}, {"TearCount", &Aura::tears},
    {"TearSize", &Aura::tear_size}, {"TearRise", &Aura::tear_rise}, {"TearLast", &Aura::tear_last}, {"TearVariety", &Aura::tear_variety},
    {"TearLarge", &Aura::tear_large}, {"TearLargeSize", &Aura::tear_large_size}, {"TipBits", &Aura::bits}, {"BitSize", &Aura::bit_size},
    {"BitRise", &Aura::bit_rise}, {"BitLast", &Aura::bit_last}, {"DashTurn", &Aura::dash_turn}, {"DashTailWidth", &Aura::dash_tail_width},
    {"DashTailHeat", &Aura::dash_tail_heat}, {"StandTail", &Aura::stand_tail}, {"ChargeTail", &Aura::charge_tail}, {"LowKiOutline", &Aura::low_outline},
    {"HighKiSpikes", &Aura::high_spikes}, {"FullBurst", &Aura::full_burst}, {"RagingBurst", &Aura::raging_burst}, {"BlastDome", &Aura::blast_dome},
    {"BlastFlash", &Aura::blast_flash}, {"BlastPillar", &Aura::blast_pillar}, {"BlastArcs", &Aura::blast_arcs}, {"BlastLines", &Aura::blast_lines},
    {"BlastSize", &Aura::blast_size}, {"GroundFade", &Aura::ground_fade}, {"SeeThrough", &Aura::see_through}, {"Smoke", &Aura::smoke}, {"Streams", &Aura::streams},
    {"Softness", &Aura::softness}, {"Hot", &Aura::hot}, {"GlowSpread", &Aura::glow_spread}, {"CloudBlur", &Aura::cloud_blur}, {"CloudDepth", &Aura::cloud_depth},
    {"OuterGlowWidth", &Aura::outer_width}, {"OuterGlowOwn", &Aura::outer_own}, {"BoltTwist", &Aura::bolt_twist}, {"BoltLight", &Aura::bolt_light}};
constexpr std::pair<const char*, float Aura::Power::*> kPowers[] = {
    {"Size", &Aura::Power::size}, {"Height", &Aura::Power::height}, {"Spikes", &Aura::Power::spikes}, {"Count", &Aura::Power::count}, {"Length", &Aura::Power::length},
    {"Speed", &Aura::Power::speed}, {"Pulse", &Aura::Power::pulse}, {"Glow", &Aura::Power::glow}, {"Lightning", &Aura::Power::lightning}};
constexpr std::pair<const char*, Aura::Color Aura::*> kColors[] = {{"Edge", &Aura::edge}, {"Body", &Aura::body}, {"Core", &Aura::core},
                                                                  {"Outline", &Aura::outline}, {"Bolt", &Aura::bolt}, {"BoltGlow", &Aura::bolt_glow},
                                                                  {"InnerEdge", &Aura::inner_edge}, {"InnerBody", &Aura::inner_body}, {"InnerLightColour", &Aura::inner_light_color},
                                                                  {"KiCore", &Aura::ki_core}, {"OuterGlowNear", &Aura::outer_near}};

// These numbers decide how much is drawn, so none may be out of all measure.
float number(const json& value, const std::string& name, float least) {
    const float result = value.is_number() ? value.get<float>() : value.is_boolean() ? value.get<bool>() : NAN;
    if (!(result >= least && result <= 16)) throw std::runtime_error(name + " must be a number from " + std::to_string(int(least)) + " to 16");
    return result;
}

Aura read_aura(const fs::path& file) {
    std::istringstream stream = open_mod_file(file);
    const json root = json::parse(stream), &look = root.at("look");
    Aura aura;
    aura.name = look.value("Name", utf8(file.stem()));
    for (const json& id : root.at("characters")) aura.characters.push_back(id.get<uint32_t>());
    const auto choice = [&](const char* name, std::initializer_list<const char*> names, auto& to) {
        if (!look.contains(name)) return;
        const std::string value = look[name].get<std::string>();
        const auto found = std::ranges::find(names, value);
        if (found == names.end()) throw std::runtime_error(std::string(name) + " " + value + " is unknown");
        to = static_cast<std::remove_reference_t<decltype(to)>>(found - names.begin());
    };
    choice("Shape", {"Strokes", "Spikes", "Tongues", "Fire", "None", "Classic"}, aura.shape);
    choice("Heart", {"None", "Flame", "Cloud"}, aura.heart);
    for (const auto& [name, member] : kNumbers)
        if (look.contains(name)) aura.*member = number(look[name], name, member == &Aura::ki_edge_light ? -1 : 0);
    for (const auto& [prefix, power] : {std::pair{"Full", &aura.full}, {"Raging", &aura.raging}})
        for (const auto& [name, member] : kPowers)
            if (const std::string whole = std::string(prefix) + name; look.contains(whole)) power->*member = number(look[whole], whole, 0);
    for (const auto& [name, member] : kColors)
        if (look.contains(name)) {
            const json& color = look[name];
            for (size_t i = 0; i < 3; ++i) (aura.*member)[i] = number(color.is_object() ? color.at(std::string(1, "XYZ"[i])) : color.at(i), name, -1);
        }
    if (root.contains("game") && root["game"].contains("SpeedBlur")) aura.haze = number(root["game"]["SpeedBlur"], "SpeedBlur", 0);
    return aura;
}

}  // namespace

std::vector<Aura> find_auras(const fs::path& modloader, std::vector<Diagnostic>& diagnostics) {
    std::vector<Aura> auras;
    std::vector<fs::path> folders = folders_of(modloader, "AuraCreator");
    folders.insert(folders.begin(), modloader.parent_path() / "AuraCreator");  // where the original has it
    for (const fs::path& folder : folders) {
        if (is_link(folder)) continue;
        std::error_code error;
        std::vector<fs::path> files;
        for (const auto& entry : fs::directory_iterator(folder, error))
            if (lower(utf8(entry.path().extension())) == ".json" && is_own_file(entry.path(), folder)) files.push_back(entry.path());
        std::ranges::sort(files);
        for (const fs::path& file : files) try {
                auras.push_back(read_aura(file));
            } catch (const std::exception& e) {
                diagnostics.push_back({"aura_ignored", utf8(file.filename()), e.what(), file});
            }
    }
    return auras;
}

}  // namespace rb2::modloader
