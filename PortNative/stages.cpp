#include "stages.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <map>
#include <stdexcept>

#include "asset_name.h"
#include "container.h"
#include "mod_file.h"
#include "packed_file.h"
#include "paths.h"
#include "stage_extras.h"

namespace rb2::modloader {
namespace {

namespace fs = std::filesystem;

std::vector<std::string> fields_of(std::string line) {
    if (line.ends_with('\r')) line.pop_back();
    std::vector<std::string> fields;
    for (size_t at = 0;;) {
        const size_t tab = line.find('\t', at);
        fields.push_back(line.substr(at, tab - at));
        if (tab == std::string::npos) return fields;
        at = tab + 1;
    }
}

// Words with a number behind each.
std::optional<std::array<float, 3>> read_water(const fs::path& file) {
    if (!is_file(file) || is_link(file)) return {};
    std::istringstream stream = open_mod_file(file);
    std::array<std::optional<float>, 3> found;
    std::string word;
    for (float value; stream >> word >> value;)
        for (const auto& [name, i] : {std::pair{"center_x", 0u}, {"center_z", 1u}, {"radius", 2u}})
            if (word == name) found[i] = value;
    if (!found[0] || !found[1] || !found[2] || !(*found[2] > 0)) return {};
    return {{*found[0], *found[1], *found[2]}};
}

Stage read_stage(const std::map<std::string, std::string>& row, const fs::path& maps, const DiscFile& disc, const fs::path& cache, std::vector<Diagnostic>& diagnostics) {
    Stage stage;
    const std::string &base = row.at("base_stage_id"), &name = row.at("display_name"), &directory = row.at("directory");
    const auto [stop, error] = std::from_chars(base.data(), base.data() + base.size(), stage.base);
    if (error != std::errc() || stop != base.data() + base.size() || stage.base > 13) throw std::runtime_error("base_stage_id must be 0 through 13");
    stage.name = name.empty() ? "Stage" : name.substr(0, 64);
    const fs::path folder = maps / from_utf8(directory);
    if (directory.empty() || !is_own_folder(folder, maps)) throw std::runtime_error("its folder is missing or not inside Maps");
    const std::string& slot = row.at("slot_id");
    if (const fs::path picture = maps / "Thumbnails" / from_utf8("map_" + std::string(3 - std::min<size_t>(slot.size(), 3), '0') + slot + ".png"); is_own_file(picture, maps)) stage.picture = picture;
    std::error_code failed;
    for (const auto& entry : fs::directory_iterator(folder, failed)) {
        const std::string file = lower(utf8(entry.path().filename())), stem = file.substr(0, file.rfind('.'));
        if (!is_packed_name(file) || !stem.starts_with("map_") || stem.size() < 6 || !is_own_file(entry.path(), folder)) continue;
        const std::string part = stem.substr(6);  // behind the two digits
        fs::path* const place = part.empty() ? &stage.scene : part == "_i" ? &stage.indices : part == "_v" ? &stage.vertices : nullptr;
        if (!place) continue;
        if (const Container container = inspect_container(entry.path()); !container.packed) throw std::runtime_error(utf8(entry.path().filename()) + " cannot be used: " + container.reason);
        *place = entry.path();
    }
    if (stage.scene.empty() || stage.indices.empty() || stage.vertices.empty()) throw std::runtime_error("it needs map_NN, map_NN_i and map_NN_v (.zpak or .pak)");
    // Folders of this name can be in several mods: Cache/Rb2Mods/<mod>/Maps
    std::string cache_name = maps.parent_path().parent_path().filename() == "Rb2Mods" ? utf8(maps.parent_path().filename()) + "-" + directory : directory;
    std::ranges::replace_if(cache_name, [](char c) { return c == '/' || c == '\\'; }, '-');
    convert_ps3_stage(stage.scene, stage.indices, stage.vertices, stage.base, row.at("import_mode") == "paired", disc, cache / from_utf8(cache_name));
    if (row.at("import_mode") == "converted") try {
            apply_stage_extras(stage.scene, stage.indices, stage.vertices, folder, cache.parent_path() / "StageExtras" / from_utf8(cache_name));
        } catch (const std::exception& e) {
            diagnostics.push_back({"stage_extras_ignored", stage.name, e.what(), folder});
        }
    stage.water = read_water(folder / "water_region.txt");
    // The game keeps places in memory as large as its own largest stage needs. A larger file gets memory of its own (MakeRoom in hooks.cpp), of which
    // there is this much for all three.
    constexpr uint64_t kRoom = 56u << 20;
    uint64_t larger = 0;
    for (const auto& [file, room] : {std::pair{&stage.scene, 0x5A2800u}, {&stage.indices, 0x99F000u}, {&stage.vertices, 0x26B9000u}})
        if (const uint64_t size = unpacked_size(*file); size > room) larger += size;
    if (larger > kRoom) throw std::runtime_error("it is too large: the game has room for " + std::to_string(kRoom >> 20) + " MB of files larger than its own, and this has " + std::to_string((larger + (1 << 20) - 1) >> 20) + " MB");
    stage.large = larger;
    const std::string landscape = std::string("map_") + char('0' + stage.base / 10) + char('0' + stage.base % 10) + ".spr";  // without it the game stops
    if (!std::ranges::contains(read_packed_file(stage.scene).parts, landscape, [](const auto& part) { return lower(part.name); }))
        throw std::runtime_error(utf8(stage.scene.filename()) + " has no " + landscape + ", so it does not fit base_stage_id " + base);
    return stage;
}

// What the game's own player takes: ADX with one or two channels, not encrypted.
void check_song(const fs::path& file) {
    std::array<uint8_t, 20> head{};
    open_mod_file(file).read(reinterpret_cast<char*>(head.data()), head.size());
    if (head[0] != 0x80 || head[1] || head[4] != 3 || head[5] != 18 || head[6] != 4) throw std::runtime_error("it is not an ADX sound");
    if (head[7] < 1 || head[7] > 2) throw std::runtime_error("it has more than two channels");
    if (head[19]) throw std::runtime_error("it is encrypted");
}

}  // namespace

std::vector<fs::path> find_songs(const fs::path& modloader, std::vector<Diagnostic>& diagnostics) {
    std::vector<fs::path> songs;
    for (const fs::path& music : folders_of(modloader, "Music")) {
        if (is_link(music)) continue;
        std::error_code error;
        for (const auto& entry : fs::directory_iterator(music, error)) {
            const std::string name = utf8(entry.path().filename());
            if (!lower(name).ends_with(".adx") || !is_own_file(entry.path(), music)) continue;
            try {
                check_song(entry.path());
                songs.push_back(entry.path());
            } catch (const std::exception& e) {
                diagnostics.push_back({"song_ignored", name, e.what(), entry.path()});
            }
        }
    }
    std::ranges::sort(songs, {}, [](const fs::path& song) { return lower(utf8(song.stem())); });
    return songs;
}

Props find_props(const fs::path& modloader, std::vector<Diagnostic>& diagnostics) {
    constexpr uint32_t kFirst = 100, kLast = 255;
    std::vector<fs::path> folders = folders_of(modloader, "Props");
    std::error_code error;
    for (const fs::path& characters : folders_of(modloader, "Characters"))
        for (const auto& character : fs::directory_iterator(characters, error))
            if (character.is_directory(error)) folders.push_back(character.path() / "Props");
    std::vector<fs::path> found;
    for (const fs::path& folder : folders) {
        if (is_link(folder)) continue;
        const size_t first = found.size();
        for (const auto& entry : fs::directory_iterator(folder, error))
            if (entry.is_directory(error) && !is_link(entry.path())) found.push_back(entry.path());
        std::sort(found.begin() + ptrdiff_t(first), found.end());
    }
    Props props;
    for (const fs::path& folder : found) {
        const std::string name = utf8(folder.filename());
        const auto ignore = [&](const std::string& why) { diagnostics.push_back({"prop_ignored", name, why, folder}); };
        uint32_t number = 0;
        const auto [stop, wrong] = std::from_chars(name.data(), name.data() + name.size(), number);
        if (wrong != std::errc() || stop != name.data() + 3 || !name.substr(3).starts_with('_') || number < kFirst || number > kLast) {
            ignore("its folder must begin with a number from 100 to 255 and _");
            continue;
        }
        std::array<fs::path, 3> files;
        std::string reason;
        for (const auto& entry : fs::directory_iterator(folder, error)) {
            const std::string file = lower(utf8(entry.path().stem()));
            const size_t which = file.size() < 2 || file[file.size() - 2] != '_' ? 3 : std::string_view("siv").find(file.back());
            if (which > 2 || !is_packed_name(utf8(entry.path().filename())) || !is_own_file(entry.path(), folder)) continue;
            if (const Container container = inspect_container(entry.path()); !container.packed || container.platform == Platform::Ps3) reason = utf8(entry.path().filename()) + " cannot be used: " + (container.packed ? "it is a file of the PS3 game" : container.reason);
            files[which] = entry.path();
        }
        if (reason.empty() && std::ranges::any_of(files, &fs::path::empty)) reason = "it needs three files that end in _s, _i and _v (.zpak)";
        if (!reason.empty()) ignore(reason);
        else if (!props.emplace(number, files).second) ignore("another mod has a prop with this number");
    }
    return props;
}

std::vector<Stage> find_stages(const fs::path& modloader, std::vector<Diagnostic>& diagnostics, const DiscFile& disc) {
    std::vector<Stage> stages;
    for (const fs::path& maps : folders_of(modloader, "Maps")) {
        const fs::path list = maps / "maps.tsv";
        if (is_link(maps) || !is_own_file(list, maps)) continue;
        std::istringstream stream = open_mod_file(list);
        std::string line;
        std::getline(stream, line);
        if (line.starts_with("\xEF\xBB\xBF")) line.erase(0, 3);
        const auto names = fields_of(line);
        while (std::getline(stream, line)) {
            const auto fields = fields_of(line);
            if (line.empty() || line == "\r" || line[0] == '#') continue;
            std::map<std::string, std::string> row{{"slot_id", ""}, {"base_stage_id", ""}, {"directory", ""}, {"display_name", ""}, {"import_mode", ""}};
            for (size_t i = 0; i < std::min(names.size(), fields.size()); ++i) row[names[i]] = fields[i];
            try {
                stages.push_back(read_stage(row, maps, disc, modloader / "Cache" / "PS3Maps", diagnostics));
            } catch (const std::exception& e) {
                diagnostics.push_back({"stage_ignored", row["display_name"], e.what(), list});
            }
        }
    }
    return stages;
}

}  // namespace rb2::modloader
