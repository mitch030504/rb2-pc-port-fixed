#include "mods.h"

#include <algorithm>
#include <mutex>
#include <set>
#include <utility>

#include <rex/filesystem/file_system_error.h>
#include <rex/filesystem/file_system_factory.h>
#include <rex/filesystem/stfs.h>
#include <rex/logging/log_category.h>

#include "../../PortNative/mod_file.h"
#include "../../PortNative/patched_archive.h"
#include "../../PortNative/paths.h"
#include "../../PortNative/rb2mod_install.h"
#include "hook.h"

namespace fs = std::filesystem;
namespace mods = rb2::modloader;
using namespace rex::filesystem;

namespace {

const char boot[] = {
#embed "../names/st_pack_boot_pt_x360.txt"
};
const char characters[] = {
#embed "../names/st_pack_battle_character_pt_x360.txt"
};
const char maps[] = {
#embed "../names/st_pack_battle_map_pt_x360.txt"
};
const char others[] = {
#embed "../names/st_pack_battle_others_pt_x360.txt"
};
const char progress[] = {
#embed "../names/st_pack_progress_pt_x360.txt"
};
const char sound[] = {
#embed "../names/st_pack_sound_pt_x360.txt"
};

class Reader final : public IFileReader {
public:
    explicit Reader(const mods::ArchivePatch& patch) : size_(patch.size), archive_(patch) {}
    rex::u64 GetSize() const override { return size_; }
    rex::Result<size_t> Read(std::span<rex::u8> buffer, rex::u64 offset) override {
        try {
            const std::lock_guard lock(mutex_);
            return archive_.read(buffer.data(), buffer.size(), offset);
        } catch (const std::exception& error) {
            return std::unexpected(BuildError(FileSystemError::kIO, error.what()));
        }
    }

private:
    const rex::u64 size_;
    std::mutex mutex_;
    mods::PatchedArchive archive_;
};

// The folder data\X360 with only the archives that mods change.
class Overlay final : public IFileSystemProvider {
public:
    std::map<std::string, mods::ArchivePatch> archives;  // by name

    rex::Result<FileStat> Stat(std::string_view path) override {
        const std::string wanted = mods::lower(std::string(path));
        if (wanted.empty() || wanted == "data" || wanted == "data\\x360") return folder(wanted.size() == 9 ? "X360" : wanted);
        if (const auto* archive = find(wanted)) return file(wanted.substr(wanted.rfind('\\') + 1), *archive);
        return missing(path);
    }
    rex::Result<std::vector<FileStat>> List(std::string_view path) override {
        const std::string wanted = mods::lower(std::string(path));
        if (wanted.empty()) return std::vector{folder("data")};
        if (wanted == "data") return std::vector{folder("X360")};
        if (wanted != "data\\x360") return missing(path);
        std::vector<FileStat> list;
        for (const auto& [name, archive] : archives) list.push_back(file(name, archive));
        return list;
    }
    rex::Result<std::unique_ptr<IFileReader>> Open(std::string_view path) override {
        if (const auto* archive = find(mods::lower(std::string(path)))) return std::make_unique<Reader>(*archive);
        return missing(path);
    }

private:
    const mods::ArchivePatch* find(const std::string& path) const {
        const std::string folder = "data\\x360\\";
        const auto found = path.starts_with(folder) ? archives.find(path.substr(folder.size())) : archives.end();
        return found == archives.end() ? nullptr : &found->second;
    }
    static std::unexpected<rex::Error> missing(std::string_view path) { return std::unexpected(BuildError(FileSystemError::kNotFound, std::string(path))); }
    static FileStat folder(const std::string& name) {
        FileStat stat;
        stat.name = name;
        stat.attributes = FileAttributes::kDirectory;
        return stat;
    }
    static FileStat file(const std::string& name, const mods::ArchivePatch& archive) {
        FileStat stat;
        stat.name = name;
        stat.attributes = FileAttributes::kReadOnly;
        stat.size = archive.size;
        return stat;
    }
};

// Where an archive is: in the game's folder or in its disc image.
mods::FileRange locate(const fs::path& game, const std::string& name) {
    if (fs::is_directory(game)) {
        const fs::path file = game / "data" / "X360" / name;
        return {file, 0, fs::file_size(file)};
    }
    const auto image = REX_INTERFACE(IFileSystemFactory)->OpenContainer(game);
    const auto* file = image ? (*image)->Find("data\\X360\\" + name) : nullptr;
    if (!file || (*image)->GetType() != ContainerType::kGDFX || file->extents.size() != 1) throw std::runtime_error("mods need the game as a folder or a disc image");
    return {game, file->extents[0].offset, file->extents[0].length};
}

// Stays for as long as the game runs.
struct Added {
    mods::ModFolders folders;
    mods::CharacterRegistry registry;
    std::unique_ptr<mods::AddedCharacters> characters;
    // The file with the tables for fights, when the forms do not have a number each.
    mods::Bytes fight_file;
    size_t fight_tables = 0;  // in it
    fs::path fight_path;
    bool fight_changed = false;
    std::vector<mods::Stage> stages;
    std::vector<fs::path> songs;
    mods::Props props;
    std::vector<mods::Aura> auras;
    mods::Features features;
    mods::ModelFiles model_files;
    mods::Bytes first_game_shaders;
    mods::UltimateItems ultimate_items;
    fs::path modloader;
    std::vector<fs::path> files;          // go behind the others in the archive of characters
    std::vector<AddedFilePlace> places;   // of these
};
Added added;
std::unique_ptr<mods::ButtonIcons> button_icons;
fs::path game_files;

void collect_files() {
    std::set<const mods::AcceptedMod*> done;
    std::vector<fs::path>& files = added.files;
    for (const auto& form : added.characters->forms()) {
        const mods::AcceptedMod& mod = *form.form->mod;
        if (!done.insert(&mod).second) continue;
        for (const auto& archive : mod.archives.archives) files.push_back(archive.path);
        for (const auto& voice : mod.archives.voices) files.push_back(voice.path);
        if (!mod.sources) continue;
        std::vector<mods::PartSources> parts = mod.sources->forms;
        parts.push_back(mod.sources->character);
        for (const auto& part : parts)
            for (const auto& source : {part.hud, part.character_select}) {
                std::error_code error;
                if (source.local)
                    for (const auto& entry : fs::directory_iterator(*source.local, error))
                        if (mods::is_packed_name(mods::utf8(entry.path().filename())) && mods::is_own_file(entry.path(), mod.folder)) files.push_back(entry.path());
            }
    }
    for (const auto& picture : added.characters->pictures())
        if (!picture.pixels.empty()) files.push_back(picture.pixels);
    std::ranges::sort(files);
    files.erase(std::ranges::unique(files).begin(), files.end());
}

// Files of one of the game's archives by their name in its list.
mods::DiscFile disc_file(const fs::path& game, const char* archive, std::string_view names) {
    return [=](const std::string& name) {
        size_t at = 0;
        for (uint32_t number = 0; at < names.size(); ++number) {
            const size_t end = std::min(names.find('\n', at), names.size());
            if (names.substr(at, end - at) == name) return mods::read_archived_file(locate(game, archive), number);
            at = end + 1;
        }
        throw std::runtime_error("the game has no " + name);
    };
}

// Writes the game's tables with the added characters in them, and gives the file.
fs::path write_tables(const mods::Bytes& original, const fs::path& cache, const char* name, void (mods::AddedCharacters::*extend)(mods::PackedFile&)) {
    mods::PackedFile file = mods::read_packed_data(original);
    (added.characters.get()->*extend)(file);
    const mods::Bytes bytes = mods::pack(file);
    fs::create_directories(cache);
    const fs::path path = cache / name;
    mods::ModFileWriter out(path, mods::any_protected(), bytes.size());  // encrypted if there may be something of a protected mod in it
    if (!out.write(bytes.data(), bytes.size()) || !out.close()) throw std::runtime_error("cannot write " + mods::utf8(path));
    return path;
}

mods::Bytes read_file(const fs::path& path) {
    std::istringstream stream = mods::open_mod_file(path);
    return {std::istreambuf_iterator<char>(stream), {}};
}

}  // namespace

const mods::ButtonIcons* GetButtonIcons() { return button_icons.get(); }
mods::Bytes ReadProgressFile(uint32_t number) { return mods::read_archived_file(locate(game_files, "st_pack_progress_pt_x360.afs"), number); }
const mods::AddedCharacters* GetAddedCharacters() { return added.characters.get(); }
namespace {
void write_fight_file() {
    if (!added.fight_changed) return;
    added.characters->write_fight_tables(&added.fight_file[added.fight_tables]);
    mods::ModFileWriter out(added.fight_path, mods::any_protected(), added.fight_file.size());
    if (!out.write(added.fight_file.data(), added.fight_file.size()) || !out.close()) REXLOG_WARN("mods: the fighters cannot be written into {}", mods::utf8(added.fight_path));
    added.fight_changed = false;
}
// The game has the menus' tables all the time, and those for fights from the start of a fight to its end.
void write_into_game(uint8_t* base) {
    const auto word = [memory = Memory{base}](uint32_t at) { return at ? memory.get(at) : 0; };
    if (const uint32_t resident = word(word(0x8264C2D0) + 16)) {
        const uint32_t files = word((word(resident + 40) == 1 ? resident : word(resident + 12)) + 104);
        if (!added.characters->write_menu_tables(base + word(files + 48) + word(word(files + 68) + 112))) REXLOG_WARN("mods: the menus' tables are not where they should be");
    }
    const uint32_t battle = word(0x8264C31C), fight = battle ? word(battle + 60) : 0, tables = fight ? word(fight) : 0;
    if (tables) added.characters->write_fight_tables(base + tables);
    added.fight_changed = true;
}
}  // namespace
void SeatForMenu(uint8_t* base, std::span<const mods::AddedForm* const> forms) {
    if (added.fight_tables && added.characters->seat(forms)) write_into_game(base);
}
void SeatForFight(uint8_t* base, std::span<const mods::AddedForm* const> forms, std::span<const uint32_t> others) {
    if (!added.fight_tables) return;
    if (added.characters->seat_fight(forms, others)) write_into_game(base);
    write_fight_file();
}
const std::vector<mods::Stage>& GetStages() { return added.stages; }
const std::vector<fs::path>& GetSongs() { return added.songs; }
const mods::Props& GetProps() { return added.props; }
const std::vector<mods::Aura>& GetAuras() { return added.auras; }
const mods::Features& GetFeatures() { return added.features; }
const mods::Bytes& GetFirstGameShaders() { return added.first_game_shaders; }
const mods::ModelFiles& GetModelFiles() { return added.model_files; }
const mods::UltimateItems& GetUltimateItems() { return added.ultimate_items; }
const fs::path& GetModloader() { return added.modloader; }
fs::path GetUltimateFile(const char* name) { return added.modloader / "UltimateCustomize" / name; }
const AddedFilePlace* GetAddedFile(const fs::path& file) {
    const size_t place = size_t(std::ranges::find(added.files, file) - added.files.begin());
    return place < added.places.size() ? &added.places[place] : nullptr;
}
const AddedFilePlace* GetAddedFile(uint32_t number) {
    return !added.places.empty() && number - added.places[0].number < added.places.size() ? &added.places[number - added.places[0].number] : nullptr;
}

std::string GetSoundName(uint32_t number) {
    const std::string_view names(sound, sizeof sound);
    size_t at = 0;
    while (number-- && at < names.size()) at = names.find('\n', at) + 1;
    return std::string(names.substr(at, names.find('\n', at) - at));
}

std::shared_ptr<IFileSystemProvider> FindMods(const fs::path& game, const fs::path& modloader) {
    game_files = game;
    try {
        const auto boot_archive = locate(game, "st_pack_boot_pt_x360.afs");
        button_icons = std::make_unique<mods::ButtonIcons>(mods::read_archived_file(boot_archive, 22), mods::read_archived_file(boot_archive, 23));
    } catch (const std::exception& error) {
        REXLOG_WARN("no PlayStation button pictures: {}", error.what());
    }
    added = {};
    added.modloader = modloader;
    if (const auto packed = mods::install_rb2mods(modloader); packed.mods)
        REXLOG_INFO("mods: {} .rb2mod files, {} refused (see Modloader/Cache/Logs/rb2mod.log)", packed.mods, packed.rejected);
    added.folders = mods::scan_mod_folders(modloader, disc_file(game, "st_pack_battle_character_pt_x360.afs", {characters, sizeof characters}));
    std::vector<mods::Diagnostic> stage_diagnostics;
    added.model_files = mods::find_model_files(modloader, stage_diagnostics);
    mods::use_other_models(added.model_files, added.folders, {characters, sizeof characters}, [&](uint32_t number) { return mods::read_archived_file(locate(game, "st_pack_battle_character_pt_x360.afs"), number); },
                           modloader / "Cache" / "Xv2Models", stage_diagnostics);
    added.registry = mods::register_characters(added.folders.mods);
    added.characters = std::make_unique<mods::AddedCharacters>(added.registry);
    const auto& found = added.folders;
    for (const auto* list : std::initializer_list<const std::vector<mods::Diagnostic>*>{&added.folders.diagnostics, &added.registry.diagnostics})
        for (const auto& d : *list) REXLOG_INFO("mods: {} {}: {}", d.status, d.mod, d.message);

    std::map<std::string, std::map<uint32_t, fs::path>> by_number;
    if (!added.characters->forms().empty() || !added.characters->edited().empty()) try {
        constexpr uint32_t kMenuFile = 22, kFightFile = 53;
        const std::string boot_file = "st_pack_boot_pt_x360.afs", others_file = "st_pack_battle_others_pt_x360.afs";
        const fs::path cache = modloader / "Cache" / "AddedCharacters";
        // A file of an archive, from a mod if one replaces it.
        const auto file_of = [&](const std::string& archive, const std::string& name, uint32_t number) {
            for (const char* end : {".pak", ".zpak"})
                if (const auto mod = found.replacements.find(name + end); mod != found.replacements.end()) return read_file(mod->second.path);
            return mods::read_archived_file(locate(game, archive), number);
        };
        const auto fight_file = [&](const std::string& name, uint32_t number) { return file_of(others_file, name, number); };
        const auto number_of = [](std::string_view names, const std::string& name) { return uint32_t(std::ranges::count(names.substr(0, names.find(name + ".zpak")), '\n')); };
        by_number["boot"][kMenuFile] = write_tables(mods::read_archived_file(locate(game, boot_file), kMenuFile), cache, "menu.pak", &mods::AddedCharacters::extend_menu_file);
        by_number["battle_others"][kFightFile] = write_tables(fight_file("operate_resident_param", kFightFile), cache, "fight.pak", &mods::AddedCharacters::extend_fight_file);
        if (added.characters->forms().size() > mods::AddedCharacters::kSeats) {
            added.fight_path = cache / "fight.pak";
            added.fight_file = read_file(added.fight_path);
            for (uint32_t i = 0; i < mods::read_u32(added.fight_file, 8); ++i)
                if (std::string_view(reinterpret_cast<const char*>(&added.fight_file.at(16 + i * 48 + 16)), 32).starts_with("operate_resident_param")) added.fight_tables = mods::read_u32(added.fight_file, 16 + i * 48);
        }
        if (!added.characters->attack_names().empty())
            for (const std::string language : {"DE", "FR", "IT", "JP", "SP", "US"}) {
                const std::string name = "battle_screen_main_" + language + "_m";
                const uint32_t number = number_of({others, sizeof others}, name);
                by_number["battle_others"][number] = write_tables(fight_file(name, number), cache, ("names_" + language + ".pak").c_str(), &mods::AddedCharacters::extend_attack_names);
            }
        if (added.characters->renames()) try {
            const auto change = [&](const std::string& archive, std::string_view names, const std::string& name, void (mods::AddedCharacters::*extend)(mods::PackedFile&)) {
                const uint32_t number = number_of(names, name);
                by_number[archive][number] = write_tables(file_of("st_pack_" + archive + "_pt_x360.afs", name, number), cache, (name + ".pak").c_str(), extend);
            };
            // The progress archive has these names too, but the game does not use them. The list comes last: with numbers of texts that are not there the game crashes.
            for (const std::string language : {"DE", "FR", "IT", "JP", "SP", "US"}) change("boot", {boot, sizeof boot}, "db_font_" + language + "_PS3_s", &mods::AddedCharacters::extend_names);
            change("progress", {progress, sizeof progress}, "cs_main", &mods::AddedCharacters::extend_character_list);
        } catch (const std::exception& error) {
            REXLOG_WARN("mods: the game's characters keep their names: {}", error.what());
        }
        added.characters->convert_pictures(cache);
        collect_files();
        for (const auto& d : added.characters->diagnostics()) REXLOG_INFO("mods: {} {}: {}", d.status, d.mod, d.message);
        for (const auto& form : added.characters->forms())
            {
            if (form.id >= mods::AddedCharacters::kFirst) REXLOG_INFO("mods: {} {} is character {}, chosen with the base game's {}", form.name, form.form_name, form.id, form.donor);
            else REXLOG_INFO("mods: {} {} gets a number when it is chosen, with the base game's {}", form.name, form.form_name, form.donor);
        }
    } catch (const std::exception& error) {
        REXLOG_WARN("mods: the added characters are left out: {}", error.what());
        added.characters.reset();
        by_number.clear();
    }
    if (added.characters && added.characters->forms().empty() && added.characters->edited().empty()) added.characters.reset();
    added.stages = mods::find_stages(modloader, stage_diagnostics, disc_file(game, "st_pack_battle_map_pt_x360.afs", {maps, sizeof maps}));
    added.songs = mods::find_songs(modloader, stage_diagnostics);
    added.props = mods::find_props(modloader, stage_diagnostics);
    added.auras = mods::find_auras(modloader, stage_diagnostics);
    added.features = mods::find_features(modloader, stage_diagnostics);
    added.ultimate_items = mods::find_ultimate_items(modloader, GetUltimateFile("rows.txt"), stage_diagnostics);
    try {
        added.first_game_shaders = mods::read_first_game_shaders(modloader);
    } catch (const std::exception& error) {
        REXLOG_WARN("mods: no shaders of Raging Blast 1: {}", error.what());
    }
    if (!added.features.sound.empty()) REXLOG_INFO("mods: the rain has a sound");
    added.files.insert(added.files.end(), added.songs.begin(), added.songs.end());
    for (const auto& [number, prop] : added.props) {
        added.files.insert(added.files.end(), prop.begin(), prop.end());
        REXLOG_INFO("mods: prop {} is {}", number, mods::utf8(prop[0].parent_path().filename()));
    }
    for (const auto& d : stage_diagnostics) REXLOG_INFO("mods: {} {}: {}", d.status, d.mod, d.message);
    for (const auto& stage : added.stages) {
        REXLOG_INFO("mods: {} is a stage, like the game's number {}", stage.name, stage.base);
        for (const auto& file : {stage.scene, stage.indices, stage.vertices})
            if (!std::ranges::contains(added.files, file)) added.files.push_back(file);
    }
    if (found.replacements.empty() && by_number.empty() && added.files.empty()) return nullptr;

    auto overlay = std::make_shared<Overlay>();
    const std::pair<const char*, std::string_view> archives[] = {
        {"boot", {boot, sizeof boot}},     {"battle_character", {characters, sizeof characters}}, {"battle_map", {maps, sizeof maps}},
        {"battle_others", {others, sizeof others}}, {"progress", {progress, sizeof progress}},    {"sound", {sound, sizeof sound}}};
    for (const auto& [name, names] : archives) {
        const std::string file = std::string("st_pack_") + name + "_pt_x360.afs";
        try {
            const auto more = std::string_view(name) == "battle_character" ? added.files : std::vector<fs::path>{};
            auto patch = mods::patch_archive(locate(game, file), std::string(names), found.replacements, by_number[name], more);
            if (patch.replaced == 0 && more.empty()) continue;
            REXLOG_INFO("mods: {} files of {} come from mods", patch.replaced, file);
            for (const auto& place : patch.added) added.places.push_back({uint32_t(std::ranges::count(names, '\n') + added.places.size()), place.position, place.size});
            overlay->archives[file] = std::move(patch);
        } catch (const std::exception& error) {
            REXLOG_WARN("mods: {} stays as it is: {}", file, error.what());
        }
    }
    return overlay->archives.empty() ? nullptr : overlay;
}
