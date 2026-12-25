#include "other_effects.h"

#include <chrono>
#include <future>
#include <map>
#include <mutex>
#include <optional>

#include <rex/logging/log_category.h>

#include "../../PortNative/mod_file.h"
#include "../../PortNative/own_effects.h"
#include "../../PortNative/paths.h"
#include "../../PortNative/sz_effect.h"
#include "effect_packs.h"
#include "mods.h"
#include "photo_mode.h"

// Some particles of the game's own effects are never drawn, but have a mark and the number of a file, which is in the file itself. An .xv2fx can have
// several parts, and each has a particle of its own.
namespace {

using namespace rb2::modloader;
namespace fs = std::filesystem;
using Numbers = rb2::modloader::Matrix;

constexpr uint32_t kOwn = 0x58563243, kZero = 0x535A4643, kZeroSoon = 0x535A4650;  // "XV2C", "SZFC", and "SZFP" for one that comes soon

std::mutex lock;

std::string read_text(const fs::path& path) {
    std::istringstream file = open_mod_file(path);
    return {std::istreambuf_iterator<char>(file), {}};
}

const fs::path* file_of(const std::map<uint32_t, fs::path>& files, uint32_t number, const char* extension) {
    const auto file = files.find(number);
    if (file != files.end()) return &file->second;
    REXLOG_WARN("mods: there is no {} with the number {:08X} that an effect asks for", extension, number);
    return nullptr;
}

Numbers get_numbers(const Memory& memory, uint32_t at) {
    Numbers out;
    for (uint32_t i = 0; i < 16; ++i) out[i] = get_float(memory, at + i * 4);
    return out;
}
bool is_finite(const Numbers& numbers) {
    return std::ranges::all_of(numbers, [](float n) { return std::isfinite(n); });
}

void draw_corners(PPCContext& ctx, uint8_t* base, uint32_t texture, const std::vector<EffectCorner>& from, bool dark, Look look) {
    const uint32_t list = Memory{base}.get(Memory{base}.get(0x8264C508) + 52);
    look.shape = Shape::kTriangles;
    constexpr size_t kAtOnce = 3000;  // with no room for all of them some are still seen
    for (size_t first = 0; first < from.size(); first += kAtOnce) {
        std::vector<::Corner> corners;
        for (size_t i = first; i < std::min(from.size(), first + kAtOnce); ++i) {
            const EffectCorner& c = from[i];
            corners.push_back({{c.at[0], c.at[1], c.at[2]}, dark ? color({}, c.colour[3] * std::max({c.colour[0], c.colour[1], c.colour[2]})) : color({c.colour[0], c.colour[1], c.colour[2]}, c.colour[3]), c.uv[0], c.uv[1]});
        }
        draw(ctx, base, list, texture, corners, look);
    }
}

struct OwnFile {
    std::string name;
    std::optional<OwnEffect> effect;
    std::map<std::pair<int32_t, int32_t>, uint32_t> textures;  // by picture, and edges and darkness

    explicit OwnFile(uint32_t number) {
        static const auto files = find_numbered_effects(GetModloader(), ".xv2fx");
        const fs::path* const file = file_of(files, number, ".xv2fx");
        if (!file) return;
        name = utf8(file->filename());
        try {
            const std::string data = read_text(*file);
            effect.emplace(std::span(reinterpret_cast<const uint8_t*>(data.data()), data.size()));
            REXLOG_INFO("mods: {} is opened", name);
        } catch (const std::exception& error) {
            REXLOG_WARN("mods: {} is ignored: {}", name, error.what());
        }
    }
    uint32_t texture(uint8_t* base, int32_t image, int32_t edges, bool dark) {
        const auto [known, added] = textures.try_emplace({image, edges | (dark ? 16 : 0)});
        if (!added) return known->second;
        try {
            const EffectImage& from = effect->images()[size_t(image)];
            known->second = PutEffectPicture(base, fit_picture(effect_picture(from.data, from.format, from.width, from.height), from.width, from.height, EffectPictureLimit()), edges, dark).at;
        } catch (const std::exception& error) {
            REXLOG_WARN("mods: {}: {}", name, error.what());
        }
        return known->second;
    }
};

struct OwnRun {
    uint32_t number, part;
    OwnEffectRun run;
    float age;
    uint64_t seen;
};

void draw_own(PPCContext& ctx, uint8_t* base, uint32_t particle, uint32_t number, uint32_t part, float age, const Numbers& at, const Numbers& view) {
    static std::map<uint32_t, OwnFile> files;
    static std::map<uint32_t, OwnRun> runs;  // by the particle
    static uint64_t turn = 0;
    if (!(++turn & 1023)) std::erase_if(runs, [](const auto& run) { return turn - run.second.seen > 4096; });
    OwnFile& file = files.try_emplace(number, number).first->second;
    if (!file.effect || part >= file.effect->parts()) return;
    auto run = runs.find(particle);
    if (run != runs.end() && (run->second.number != number || run->second.part != part || age + 1 < run->second.age)) runs.erase(run), run = runs.end();  // another particle in the same place
    if (run == runs.end()) run = runs.emplace(particle, OwnRun{number, part, OwnEffectRun(*file.effect, part, particle ^ uint32_t(turn)), age, turn}).first;
    run->second.age = age, run->second.seen = turn;
    // Upright, and looking the way the particle does.
    const float wide = std::hypot(at[8], at[10]), x = wide < 1e-4f ? 0 : at[8] / wide, z = wide < 1e-4f ? 1 : at[10] / wide;
    run->second.run.step(age, {z, 0, -x, 0, 0, 1, 0, 0, x, 0, z, 0, at[12], at[13], at[14], 1});
    if (PhotoHidesEffects()) return;
    for (const EffectDraw& one : run->second.run.draw(view)) {
        const bool dark = one.blend == 2;  // as in effect_packs.cpp
        const uint32_t texture = one.image < 0 ? 0 : file.texture(base, one.image, one.edges, dark);
        if (texture) draw_corners(ctx, base, texture, one.corners, dark, {.solid = one.writes_depth, .over = !one.tests_depth, .glow = one.blend == 1});
    }
}

struct ZeroFile {
    std::string name;
    std::future<std::unique_ptr<SzEffect>> loading;
    std::unique_ptr<SzEffect> effect;
    std::map<int32_t, std::pair<uint32_t, Texture>> textures;  // by picture, with the version that is in it
    size_t refused = 0;

    explicit ZeroFile(uint32_t number) {
        static const auto files = find_numbered_effects(GetModloader(), ".szfx");
        const fs::path* const file = file_of(files, number, ".szfx");
        if (!file) return;
        name = utf8(file->filename());
        // These are large. Nothing is seen until it is there, so most effects begin with a particle that only asks for the file.
        loading = std::async(std::launch::async, [path = *file] {
            const std::string data = read_text(path);
            const fs::path tune = fs::path(path).replace_extension(".tune");
            std::error_code error;
            return std::make_unique<SzEffect>(Bytes(data.begin(), data.end()), fs::is_regular_file(tune, error) ? read_text(tune) : "");
        });
    }
    // Null while it is not loaded, or cannot be.
    SzEffect* get() {
        if (!loading.valid() || loading.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return effect.get();
        try {
            effect = loading.get();
            REXLOG_INFO("mods: {} is opened", name);
        } catch (const std::exception& error) {
            REXLOG_WARN("mods: {} is ignored: {}", name, error.what());
        }
        return effect.get();
    }
    // shortcut: two fighters with the same effect at the same time share its pictures, give each a file of its own if that is ever seen
    uint32_t texture(uint8_t* base, int32_t number) {
        const PlainPicture& picture = effect->picture(number);
        const uint32_t version = effect->version(number);
        const auto [known, added] = textures.try_emplace(number);
        auto& [shown, texture] = known->second;
        if (added || (shown != version && texture.at)) shown = version, texture = PutEffectPicture(base, picture, 0, false, texture);
        return texture.at;
    }
};

void draw_zero(PPCContext& ctx, uint8_t* base, uint32_t number, bool only_load, float age, const Numbers& at, const Numbers& view) {
    static std::map<uint32_t, ZeroFile> files;
    ZeroFile& file = files.try_emplace(number, number).first->second;
    SzEffect* const effect = file.get();
    if (!effect || only_load || PhotoHidesEffects()) return;
    const std::vector<SzDraw> draws = effect->draw(age, {at, view});
    for (; file.refused < effect->refused().size(); ++file.refused) REXLOG_WARN("mods: {}: {}", file.name, effect->refused()[file.refused]);
    for (const SzDraw& one : draws) {
        const uint32_t texture = one.picture < 0 ? 0 : file.texture(base, one.picture);
        if (texture || one.picture < 0) draw_corners(ctx, base, texture, one.corners, false, {.solid = one.writes_depth, .over = !one.tests_depth, .glow = one.blend == 1});
    }
}

}  // namespace

bool DrawOtherEffect(PPCContext& ctx, uint8_t* base, uint32_t particle, uint32_t record, uint32_t matrix) {
    const Memory memory{base};
    const uint32_t mark = memory.get(record + 100), number = memory.get(record + 104);
    if (mark != kOwn && mark != kZero && mark != kZeroSoon) return false;
    const uint32_t effect = memory.get(particle + 0x75C);
    const Numbers at = get_numbers(memory, matrix), view = get_numbers(memory, memory.get(memory.get(0x8264C9D0) + 0x6B0) + 16);
    if (!effect || !is_finite(at) || !is_finite(view)) return true;
    const float seconds = get_float(memory, effect + 400) * 1000, age = std::isfinite(seconds) ? seconds * 60 : 0;
    const std::lock_guard guard(lock);
    try {
        if (mark == kOwn) draw_own(ctx, base, particle, number, memory.get(record + 108), age, at, view);
        else draw_zero(ctx, base, number, mark == kZeroSoon, age, at, view);
    } catch (const std::exception& error) {
        static bool said = false;
        if (!std::exchange(said, true)) REXLOG_WARN("mods: an effect cannot be drawn: {}", error.what());
    }
    return true;
}
