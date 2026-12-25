#include "features.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>

#include "mod_file.h"
#include "paths.h"
#include "picture.h"

namespace rb2::modloader {
namespace {

namespace fs = std::filesystem;

std::vector<uint8_t> read_all(const fs::path& path) {
    constexpr uint64_t kLargest = 64 << 20;
    ModFile file(path);
    std::vector<uint8_t> data(file && file.size() <= kLargest ? file.size() : 0);
    if (data.empty() || !file.read(data.data(), data.size(), 0)) throw std::runtime_error("cannot be read, or is empty or larger than 64 MB");
    return data;
}

// Numbers with commas between them, exactly as many as there is room for.
void read_numbers(std::string_view text, std::span<float> out, float least, float most) {
    std::vector<float> read(out.size());  // all or none of them count
    for (float& number : read) {
        while (!text.empty() && (text.front() == ' ' || text.front() == '\t' || (text.front() == ',' && &number != read.data()))) text.remove_prefix(1);
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
        if (error != std::errc() || !(number >= least && number <= most)) throw std::runtime_error("must be " + std::to_string(out.size()) + " number(s) from " + std::to_string(int(least)) + " to " + std::to_string(int(most)));
        text.remove_prefix(size_t(end - text.data()));
    }
    if (text.find_first_not_of(" \t\r") != text.npos) throw std::runtime_error("has something behind its numbers");
    std::ranges::copy(read, out.begin());
}

void read_tints(const std::string& text, std::vector<Features::Tint>& tints) {  // "0:10=0.55,0.85,1.0 34:5=..."
    std::istringstream words(text);
    for (std::string word; words >> word;) {
        Features::Tint tint{};
        const size_t colon = word.find(':'), equal = word.find('=');
        const auto number = [&](size_t from, size_t to, uint32_t& out) {
            const auto [end, error] = std::from_chars(word.data() + from, word.data() + to, out);
            return error == std::errc() && end == word.data() + to;
        };
        if (colon == word.npos || equal == word.npos || colon > equal || !number(0, colon, tint.character) || !number(colon + 1, equal, tint.attack)) throw std::runtime_error("must be like 0:10=0.5,0.8,1");
        read_numbers(std::string_view(word).substr(equal + 1), tint.color, 0, 1);
        tints.push_back(tint);
    }
}

std::vector<Features::Attack> read_attacks(std::string text, char mark = '@', float most = 100) {  // "0:10@47, 0:11"
    std::ranges::replace(text, ',', ' ');
    std::istringstream words(text);
    std::vector<Features::Attack> attacks;
    for (std::string word; words >> word;) {
        Features::Attack attack{};
        const char* const end = word.data() + word.size();
        auto at = std::from_chars(word.data(), end, attack.character);
        if (at.ec == std::errc() && at.ptr != end && *at.ptr == ':') {
            at = std::from_chars(at.ptr + 1, end, attack.attack);
            if (at.ec == std::errc() && at.ptr != end && *at.ptr == mark) at = std::from_chars(at.ptr + 1, end, attack.cut);
            if (at.ec == std::errc() && at.ptr == end && attack.cut >= 0 && attack.cut <= most) {
                attacks.push_back(attack);
                continue;
            }
        }
        throw std::runtime_error("must be like 0:10" + std::string(1, mark) + "7, 0:11");
    }
    return attacks;
}

std::vector<std::array<float, 2>> read_wave(const fs::path& path);

std::vector<Features::Sound> read_sounds(std::string text, const fs::path& folder) {  // "one.wav@0, two.wav@60x0.5": the tick and the volume
    std::ranges::replace(text, ',', ' ');
    std::istringstream words(text);
    std::vector<Features::Sound> sounds;
    for (std::string word; words >> word;) {
        const size_t mark = word.rfind('@'), times = mark == word.npos ? word.npos : word.find('x', mark);
        float tick = 0, volume = 1;
        if (mark != word.npos) read_numbers(std::string_view(word).substr(mark + 1, times == word.npos ? word.npos : times - mark - 1), std::span(&tick, 1), 0, 900);
        if (times != word.npos) read_numbers(std::string_view(word).substr(times + 1), std::span(&volume, 1), 0, 4);
        const fs::path file = folder / from_utf8(word.substr(0, mark));
        if (!is_own_file(file, folder)) throw std::runtime_error("names a sound that is not in the folder");
        sounds.push_back({read_wave(file), int(tick), volume});
    }
    return sounds;
}

void read_settings(const fs::path& path, Features& look, bool rain) {
    const auto data = read_all(path);
    const bool marked = data.size() >= 3 && data[0] == 0xEF && data[1] == 0xBB && data[2] == 0xBF;  // UTF-8, as Notepad writes it
    std::istringstream lines(std::string(data.begin() + (marked ? 3 : 0), data.end()));
    Features::Course* course = nullptr;  // sections are for one kind of attack
    bool section = false;
    for (std::string line; std::getline(lines, line);) {
        const size_t equal = line.find('=');
        if (line.starts_with("[")) course = rain ? nullptr : line.starts_with("[beam]") ? &look.beam : line.starts_with("[explosion]") ? &look.explosion : nullptr, section = true;
        if (equal == line.npos || line.starts_with(";") || line.starts_with("#")) continue;
        const std::string key = line.substr(line.find_first_not_of(" \t"), line.find_last_not_of(" \t", equal - 1) + 1 - line.find_first_not_of(" \t")), value = line.substr(equal + 1);
        const auto set = [&](const char* name, std::span<float> out, float least, float most) {
            if (key == name) read_numbers(value, out, least, most);
        };
        const auto one = [](float& number) { return std::span(&number, 1); };
        try {
            if (section) {
                if (!course) continue;
                const bool beam = course == &look.beam;
                const auto part = [&](const char* name, float& out, float usual, float most) {
                    if (key == name) read_numbers(value, one(out), 0, most), out /= usual;
                };
                set("freeze_at", one(course->freeze_at), 0, 100), set("impact_start", one(course->impact_start), 0, 290), set("impact_frames", one(course->impact_frames), 1, 900);
                set("impact_color", course->impact_color, 0, 1), part("impact_size", course->impact_size, beam ? 24 : 13, 90), part("planet_radius", course->planet_radius, beam ? 12 : 20, 60);
                set("scale", one(course->scale), 0, 10), set("reference_frame", one(course->reference_tick), 0, 900), set("planet_offset", one(course->planet_offset), 0, 90);
                set("planet_screen_angle", one(course->planet_angle), -360, 360), set("effect_size", one(course->effect_size), 0, 10), set("ut_blast_size", one(look.blast_size), 0, 50);
                if (key == "sounds") course->sounds = read_sounds(value, path.parent_path());
            } else if (rain) {
                set("rise_seconds", one(look.rise_seconds), 0, 60), set("fall_seconds", one(look.fall_seconds), 0, 60), set("speed", one(look.speed), 1, 200), set("wind", look.wind, -100, 100);
                set("density", one(look.density), 0, 4), set("brightness", one(look.brightness), 0, 4), set("color", look.color, 0, 1), set("splashes", one(look.splashes), 0, 4);
                set("splash_size", one(look.splash_size), 0, 2), set("splash_color", look.splash_color, 0, 1), set("volume", one(look.volume), 0, 2);
                set("splash_seconds", one(look.splash_seconds), .05f, 1);
                for (size_t i = 0; const char* const name : {"near", "middle", "far"}) {
                    auto& drops = look.drops[i++];
                    set(name, drops, 0, 30000), drops[0] = std::clamp(drops[0], 1.f, 1000.f);
                }
            } else {
                set("hp_percent", one(look.hp_percent), 0, 100), set("resume_speed", one(look.resume_speed), 1, 16);
                set("flash_frames", one(look.flash_frames), 0, 290), set("sky_brightness", one(look.sky_brightness), 0, 4), set("planet_brightness", one(look.planet_brightness), 0, 4);
                if (key == "freeze_at") read_numbers(value, one(look.beam.freeze_at), 0, 100), look.explosion.freeze_at = look.beam.freeze_at;
                if (key == "beam_skills") look.beams = read_attacks(value);
                if (key == "explosion_skills") look.explosions = read_attacks(value);
                if (key == "off_skills") look.without = read_attacks(value);
                if (key == "own_beam") look.own_beams = read_attacks(value);
                if (key == "ut_beam_colors") look.effect_colours = read_attacks(value, '=', 10);
                if (key == "effect_sizes") look.effect_sizes = read_attacks(value, '=', 10);
                for (const auto& [name, sign] : {std::pair{"roll_sign", &look.roll_sign}, std::pair{"right_sign", &look.right_sign}}) set(name, one(*sign), -100, 100), *sign = *sign < 0 ? -1.f : 1.f;
                set("scale", one(look.scale), .01f, 10), set("anchor_height", one(look.anchor_height), -100, 100), set("sky_tiles", one(look.sky_tiles), 1, 32);
                if (key == "rush") look.rush = value.find("beam") != value.npos ? Features::Rush::kBeam : value.find("explosion") != value.npos ? Features::Rush::kExplosion : Features::Rush::kOff;
                if (key == "impact_tint") read_tints(value, look.tints);
            }
        } catch (const std::exception& e) {
            throw std::runtime_error(key + " " + e.what());
        }
    }
}

// 16 bits a sample, one or two channels, at any rate.
std::vector<std::array<float, 2>> read_wave(const fs::path& path) {
    const auto data = read_all(path);
    const auto number = [&](size_t at, size_t bytes) {
        uint32_t value = 0;
        for (size_t i = 0; i < bytes; ++i) value |= uint32_t(data[at + i]) << 8 * i;
        return value;
    };
    const auto is = [&](size_t at, const char* name) { return std::equal(name, name + 4, data.begin() + ptrdiff_t(at)); };
    uint32_t channels = 0, rate = 0;
    if (data.size() >= 12 && is(0, "RIFF") && is(8, "WAVE"))
        for (size_t at = 12; at + 8 <= data.size();) {
            const size_t size = std::min<size_t>(number(at + 4, 4), data.size() - at - 8), from = at + 8;
            if (is(at, "fmt ") && size >= 16 && (number(from, 2) == 1 || number(from, 2) == 0xFFFE) && number(from + 14, 2) == 16) channels = number(from + 2, 2), rate = number(from + 4, 4);
            if (is(at, "data") && (channels == 1 || channels == 2) && rate >= 8000 && rate <= 192000 && size >= 4 * channels) {
                const size_t count = size / (2 * channels);
                std::vector<std::array<float, 2>> sound(count * 48000 / rate);
                for (size_t i = 0; i < sound.size(); ++i) {
                    const double place = double(i) * rate / 48000;
                    const size_t before = std::min(size_t(place), count - 1), after = (before + 1) % count;  // it is a loop
                    for (uint32_t side = 0; side < 2; ++side) {
                        const auto sample = [&](size_t n) { return float(int16_t(number(from + (n * channels + (channels == 2 ? side : 0)) * 2, 2))) / 32768; };
                        sound[i][side] = std::lerp(sample(before), sample(after), float(place - double(before)));
                    }
                }
                return sound;
            }
            at = from + size + size % 2;
        }
    throw std::runtime_error("must be a wave file with 16 bits and one or two channels");
}

}  // namespace

Features find_features(const fs::path& modloader, std::vector<Diagnostic>& diagnostics) {
    Features found;
    std::vector<fs::path> folders = folders_of(modloader, "Features");
    folders.insert(folders.begin(), modloader.parent_path() / "content" / "features");
    for (const fs::path& folder : folders) {
        if (is_link(folder)) continue;
        const auto load = [&](const fs::path& file, auto&& read) {
            if (!is_own_file(file, folder)) return;
            Features changed = found;
            try {
                read(file, changed);
                found = std::move(changed);
            } catch (const std::exception& e) {
                diagnostics.push_back({"feature_ignored", utf8(file.filename()), e.what(), file});
            }
        };
        load(folder / "raging_rain" / "raging_rain.ini", [](const fs::path& file, Features& look) { read_settings(file, look, true); });
        load(folder / "raging_rain" / "rain.wav", [](const fs::path& file, Features& look) { look.sound = read_wave(file); });
        load(folder / "planet_destruction" / "planet_destruction.ini", [](const fs::path& file, Features& look) { read_settings(file, look, false); });
        for (const auto& [name, number, course] : {std::tuple{"beam", "0", &Features::beam}, std::tuple{"explosion", "1", &Features::explosion}}) {
            load(folder / "planet_destruction" / (std::string("impact_space_") + name + ".spa"), [&](const fs::path& file, Features& look) { (look.*course).path.emplace(read_all(file)); });
            load(folder / "planet_destruction" / (std::string("ut_impact_") + number + "_00.efdr"), [&](const fs::path& file, Features& look) { (look.*course).effect.effect = read_all(file); });
            load(folder / "planet_destruction" / (std::string("ut_impact_") + number + "_00_param.dat"), [&](const fs::path& file, Features& look) { (look.*course).effect.parameters = read_all(file); });
        }
        load(folder / "planet_destruction" / "ut_effect.spr", [](const fs::path& file, Features& look) { look.effect_sprites = read_all(file); });
        load(folder / "planet_destruction" / "ut_effect.vram", [](const fs::path& file, Features& look) { look.effect_pixels = read_all(file); });
        load(folder / "planet_destruction" / "space_atlas.png", [](const fs::path& file, Features& look) {
            if (picture_size(file) != std::pair(2048u, 1536u)) throw std::runtime_error("must have 2048 x 1536 pixels");
            look.space = file;
        });
    }
    return found;
}

}  // namespace rb2::modloader
