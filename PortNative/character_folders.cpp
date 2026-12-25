#include "character_folders.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <limits>
#include <set>
#include <stdexcept>

#include "asset_name.h"
#include "container.h"
#include "paths.h"
#include "ps3_effects.h"
#include "ps3_files.h"
#include "rb2mod_install.h"

namespace rb2::modloader {
namespace {

namespace fs = std::filesystem;

bool digit(char c) { return c >= '0' && c <= '9'; }
bool small_letter(char c) { return c >= 'a' && c <= 'z'; }

// "Son Goku (GT)" -> "son-goku-gt"
std::string id_text(const std::string& name) {
    std::string id;
    for (char c : lower(name)) {
        if (digit(c) || small_letter(c)) id += c;
        else if (!id.empty() && id.back() != '-') id += '-';
    }
    if (!id.empty() && id.back() == '-') id.pop_back();
    return id.empty() ? "unnamed" : id;
}

struct FolderName {
    uint32_t id;
    std::optional<uint32_t> form;
};

// "300_some_name_0": three digits, a name of small letters, digits and _, then the number of the form.
// "300_name" has no form; a longer name with a _ in it needs one.
std::optional<FolderName> parse_folder_name(const std::string& text) {
    if (text.size() < 5 || !digit(text[0]) || !digit(text[1]) || !digit(text[2]) || text[3] != '_') return std::nullopt;
    const size_t last = text.rfind('_');
    const std::string name = last == 3 ? text.substr(4) : text.substr(4, last - 4);
    if (name.empty() || name.front() == '_' || name.back() == '_' || !std::ranges::all_of(name, [](char c) { return digit(c) || small_letter(c) || c == '_'; })) return std::nullopt;
    FolderName result{uint32_t((text[0] - '0') * 100 + (text[1] - '0') * 10 + (text[2] - '0')), std::nullopt};
    if (last == 3) return result;
    const char *begin = text.data() + last + 1, *end = text.data() + text.size();
    auto [stop, error] = std::from_chars(begin, end, result.form.emplace());
    if (error != std::errc() || stop != end) return std::nullopt;
    return result;
}

bool has_packed_file(const fs::path& folder) {
    std::error_code error;
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
        const std::string extension = lower(utf8(it->path().extension()));
        if ((extension == ".pak" || extension == ".zpak") && is_file(it->path())) return true;
    }
    return false;
}

std::string safe_name(std::string id) {
    for (char& c : id)
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_' && c != '-') c = '_';
    return id;
}

class Scanner {
public:
    ModFolders result;

    Scanner(const fs::path& modloader, const DiscFile& disc) : modloader_(modloader), cache_(modloader / "Cache"), disc_(disc) {}

    void folder(const fs::path& path, const fs::path& root) {
        const std::string name = utf8(path.filename());
        AcceptedMod mod;
        mod.folder = path;
        ModManifest& manifest = mod.manifest;
        const fs::path toml = path / "mod.toml", json = path / "character.json";

        if (is_link(path) || !is_inside(path, root)) return report("unsafe_mod_directory", "legacy." + id_text(name), "reparse-point mod directories are not loaded", path);
        if (is_file(toml)) {
            try {
                manifest = read_mod_manifest(toml);
            } catch (const std::runtime_error& error) {
                return report("invalid_manifest", "legacy." + id_text(name), error.what(), toml);
            }
            if (is_file(json) && !read_config(mod, json, manifest.id)) return;
        } else if (is_file(json)) {
            if (!read_config(mod, json, "legacy." + id_text(name))) return;
            manifest.id = "character." + std::to_string(mod.config->id) + "." + id_text(name);
            manifest.name = manifest.character.name = mod.config->name;
            manifest.kind = ModKind::Addon;
            manifest.content_root = ".";
            manifest.character.requested_id = mod.config->id;
            manifest.character.content_mode = mod.config->extends ? ContentMode::Composed : ContentMode::Independent;
        } else {
            manifest.id = "legacy." + id_text(name);
            manifest.name = name;
            manifest.content_root = ".";
        }

        const auto numbers = parse_folder_name(name);
        if (!claim_id(manifest, numbers, toml)) return;
        if (!manifest.enabled) return report("disabled", manifest.id, "mod is disabled", path);

        const auto requested = manifest.character.requested_id;
        if (manifest.kind == ModKind::Transformation || manifest.kind == ModKind::Costume) {
            if (linked_folder_fits(mod, numbers)) result.mods.push_back(std::move(mod));
        } else if (manifest.kind == ModKind::Addon || (requested && *requested < 100 && mod.config)) {
            if (character_fits(mod, numbers, json)) result.mods.push_back(std::move(mod));
        } else if (retail_edit_fits(mod, toml)) {
            find_content(mod);
            if (mod.content || (requested && *requested < 100)) result.mods.push_back(std::move(mod));
        }
    }

    // Single files that the player put there: Overrides/Boot, Progress, BattleCharacter, BattleMap, BattleOthers. They win over every mod.
    void overrides() {
        AcceptedMod mod;
        mod.folder = modloader_ / "Overrides";
        if (!is_folder(mod.folder) || is_link(mod.folder)) return;
        mod.content = mod.folder;
        mod.manifest.id = mod.manifest.name = "overrides";
        mod.manifest.priority = std::numeric_limits<int32_t>::max();
        find_files(mod);
        result.mods.push_back(std::move(mod));
    }

    // Of the mods that replace the same file, the one with the highest priority wins; if several share it, none does.
    void choose_replacements() {
        struct Candidate {
            const AcceptedMod* mod;
            const fs::path* path;
        };
        std::map<std::string, std::vector<Candidate>> candidates;
        for (const AcceptedMod& mod : result.mods)
            for (const fs::path& file : mod.files) candidates[game_name(utf8(file.filename()))].push_back({&mod, &file});
        for (const auto& [name, list] : candidates) {
            const int32_t highest = std::ranges::max(list, {}, [](const Candidate& c) { return c.mod->manifest.priority; }).mod->manifest.priority;
            const auto wins = [&](const Candidate& c) { return c.mod->manifest.priority == highest; };
            const bool conflict = std::ranges::count_if(list, wins) > 1;
            for (const auto& [mod, path] : list) {
                if (mod->manifest.priority != highest) continue;
                if (conflict) report("conflict_equal_priority", mod->manifest.id, "equal-priority override conflict: " + name, *path);
                else {
                    report("override_candidate", mod->manifest.id, "accepted compatible character asset: " + name, *path);
                    result.replacements[name] = {mod->manifest.id, *path};
                }
            }
        }
    }

private:
    fs::path modloader_, cache_;
    const DiscFile& disc_;
    std::set<std::string> ids_;

    void report(const char* status, const std::string& mod, const std::string& message, const fs::path& path) { result.diagnostics.push_back({status, mod, message, path}); }

    bool read_config(AcceptedMod& mod, const fs::path& json, const std::string& id) {
        try {
            mod.config = read_character_config(json);
            return true;
        } catch (const std::runtime_error& error) {
            report("invalid_character_config", id, error.what(), json);
            return false;
        }
    }

    // The second mod with an ID gets the number of its folder behind it; a third one from the same number is refused.
    bool claim_id(ModManifest& manifest, const std::optional<FolderName>& numbers, const fs::path& toml) {
        if (ids_.insert(manifest.id).second) return true;
        const std::string numbered = numbers ? manifest.id + "-" + std::to_string(numbers->id) : "";
        if (!numbers || !ids_.insert(numbered).second) {
            report("duplicate_mod_id", manifest.id, "another mod already uses this ID", toml);
            return false;
        }
        report("duplicate_mod_id_numbered", manifest.id, "another mod already uses this ID; loaded as " + numbered, toml);
        manifest.id = numbered;
        return true;
    }

    bool refuse(const AcceptedMod& mod, const char* status, const std::string& message, const fs::path& path) {
        report(status, mod.manifest.id, message, path);
        return false;
    }

    bool character_fits(AcceptedMod& mod, const std::optional<FolderName>& numbers, const fs::path& json) {
        ManifestCharacter& character = mod.manifest.character;
        if (mod.config && !mod.config->costumes.empty()) character.costumes = mod.config->costumes;  // character.json comes before mod.toml
        if (character.costumes.empty()) character.costumes = {1};
        if (mod.manifest.kind == ModKind::Addon) {
            if (!numbers) return refuse(mod, "invalid_character_folder", "add-on folder must use id_name_form", mod.folder);
            if (character.requested_id != numbers->id) return refuse(mod, "folder_id_mismatch", "folder ID differs from character.requested_id", mod.folder);
        }
        if (!mod.config) return refuse(mod, "missing_character_config", "new character slots require character.json", json);
        if (mod.config->id != character.requested_id) return refuse(mod, "character_config_id_mismatch", "character.json ID differs from character.requested_id", json);
        if (!mod.config->extends && character.content_mode != ContentMode::Independent)
            return refuse(mod, "character_config_incomplete", "a non-independent add-on must declare extends", json);
        try {
            mod.sources = find_sources(*mod.config, mod.folder);
            PartSources& parts = mod.sources->character;
            if (!parts.parameters.local && character.parameter_record) parts.parameters.local = mod.folder / from_utf8(*character.parameter_record);
            if (!parts.attacks.local && character.attack_root) parts.attacks.local = mod.folder / from_utf8(*character.attack_root);
            mod.archives = find_archives(*mod.config, *mod.sources, mod.folder, preparation(mod));
            if (character.content_mode == ContentMode::Independent && mod.config->forms.empty())
                mod.archives.archives = find_independent_archives(mod.folder / from_utf8(mod.manifest.content_root), mod.config->id, character.costumes,
                                                                  [&](fs::path& file, size_t form) { prepare(mod, file, form, false); });
        } catch (const SourceError& error) {
            return refuse(mod, error.status, error.what(), error.path);
        }
        if (mod.manifest.kind == ModKind::Addon) report("pending_addon", mod.manifest.id, "registered without roster injection", mod.folder);
        else report("pending_retail_definition_override", mod.manifest.id, "registered as a composed retail character package", mod.folder);
        return true;
    }

    bool linked_folder_fits(const AcceptedMod& mod, const std::optional<FolderName>& numbers) {
        const bool costume = mod.manifest.kind == ModKind::Costume;
        const ManifestCharacter& character = mod.manifest.character;
        if (!numbers)
            return refuse(mod, "invalid_character_folder", costume ? "costume folder must use id_name_form" : "transformation folder must use id_name_form", mod.folder);
        if (character.base_character_id != numbers->id) return refuse(mod, "folder_id_mismatch", "folder ID differs from character.base_character_id", mod.folder);
        if (!numbers->form || character.form_id != numbers->form) return refuse(mod, "folder_form_mismatch", "folder form differs from character.form_id", mod.folder);
        report(costume ? "pending_costume" : "pending_transformation", mod.manifest.id,
               costume ? "registered as a linked costume without selection injection" : "registered without form injection", mod.folder);
        return true;
    }

    bool retail_edit_fits(const AcceptedMod& mod, const fs::path& toml) {
        const ManifestCharacter& character = mod.manifest.character;
        if (!character.requested_id) return true;
        if (*character.requested_id > 99) {  // its other files are still used
            refuse(mod, "invalid_retail_override_id", "override character.requested_id must be below 100; use kind=addon for a new native identity", toml);
            return true;
        }
        bool good = true;
        if (character.parameter_record) {
            const fs::path record = mod.folder / from_utf8(*character.parameter_record);
            if (!is_own_file(record, mod.folder))
                good = refuse(mod, "invalid_retail_parameter_record", "edited retail parameter_record is missing or unsafe", record);
        }
        if (character.attack_root) {
            const fs::path attacks = mod.folder / from_utf8(*character.attack_root);
            if (!is_own_folder(attacks, mod.folder))
                good = refuse(mod, "invalid_retail_attack_root", "edited retail attack_root is missing or unsafe", attacks);
        }
        if (good) report("pending_retail_definition_override", mod.manifest.id, "registered as a retail character definition overlay", mod.folder);
        return good;
    }

    void find_content(AcceptedMod& mod) {
        fs::path content = mod.folder / from_utf8(mod.manifest.content_root);
        if (!is_folder(content) && mod.manifest.content_root == "content" && has_packed_file(mod.folder)) {
            report("flat_character_layout", mod.manifest.id, "loading character assets directly from the character folder", mod.folder);
            content = mod.folder;
        }
        if (!is_folder(content)) report("no_content", mod.manifest.id, "content directory is absent", content);
        else if (is_link(content) || !is_inside(content, mod.folder)) report("unsafe_content_path", mod.manifest.id, "content directory escapes the mod folder", content);
        else {
            mod.content = content;
            find_files(mod);
        }
    }

    static bool is_ps3(const AcceptedMod& mod, const Container& container) { return container.platform == Platform::Ps3 || mod.manifest.platform == Platform::Ps3; }

    // For a file of an added character. `announce` is what the original does for forms only.
    void prepare(const AcceptedMod& mod, fs::path& file, size_t form, bool announce) {
        if (!is_ps3(mod, inspect_container(file))) return;
        const AcceptedPs3File accepted = accept_ps3_file(file, cache_ / "PS3Characters" / form_folder(mod, form));
        if (announce) report(accepted.status.c_str(), mod.manifest.id, "accepted native PS3 form asset", accepted.path);
        file = accepted.path;
    }

    static std::string form_folder(const AcceptedMod& mod, size_t form) { return safe_name(mod.manifest.id + "-form-" + std::to_string(form)); }

    // The result must not outlive `mod`.
    PrepareFiles preparation(const AcceptedMod& mod) {
        return {
            [&](fs::path& file, size_t form) { prepare(mod, file, form, true); },
            [&](fs::path& operation, fs::path& pixels, size_t form) {
                const Container a = inspect_container(operation), b = inspect_container(pixels);
                if (!a.packed || !b.packed || !(is_ps3(mod, a) || is_ps3(mod, b))) return;
                if (convert_ps3_moveset(operation, pixels, cache_ / "PS3Movesets" / form_folder(mod, form)))
                    report("native_ps3_moveset_pair", mod.manifest.id, "converted PS3 operate_character and effect_chara to the Xbox runtime layout", operation);
            },
            [&](fs::path& operation, fs::path& ioram, fs::path& pixels, size_t form, uint32_t attack) {
                const fs::path* files[] = {&operation, &ioram, &pixels};
                if (std::ranges::none_of(files, [&](const fs::path* file) { return is_ps3(mod, inspect_container(*file)); })) return;
                const fs::path cache = cache_ / "PS3BattleEffects" / (form_folder(mod, form) + "-blast-" + std::to_string(attack));
                if (convert_ps3_attack(operation, ioram, pixels, modloader_.parent_path() / "content" / "characters" / "blasts", disc_, cache))
                    report("native_ps3_blast_triplet", mod.manifest.id, "converted PS3 skill operation and SPR/VRAM to the Xbox runtime layout", operation);
                else report("native_xbox_blast_in_ps3_mod", mod.manifest.id, "Xbox-authored skill in a PS3 mod: used as it is (no texture conversion)", operation);
            },
        };
    }

    void find_files(AcceptedMod& mod) {
        std::vector<fs::path> files;
        add_packed_files(mod, *mod.content, files);
        std::ranges::sort(files, {}, [](const fs::path& file) { return lower(utf8(file.generic_u8string())); });
        for (const fs::path& file : files) {
            const Container container = inspect_container(file);
            if (is_ps3(mod, container)) {
                try {
                    const AcceptedPs3File accepted = accept_ps3_file(file, cache_ / "PS3Characters" / safe_name(mod.manifest.id));
                    report(accepted.status.c_str(), mod.manifest.id, "accepted native PS3 character asset", accepted.path);
                    mod.files.push_back(accepted.path);
                } catch (const std::runtime_error& error) {
                    report("ps3_asset_rejected", mod.manifest.id, error.what(), file);
                }
            } else if (container.platform == Platform::X360) mod.files.push_back(file);
            else report("unsupported_or_unknown_asset", mod.manifest.id, container.reason, file);
        }
    }

    void add_packed_files(const AcceptedMod& mod, const fs::path& folder, std::vector<fs::path>& files) {
        std::error_code error;
        for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
            const fs::path& path = it->path();
            if (is_link(path)) report("unsafe_reparse_point", mod.manifest.id, "reparse points are not loaded", path);
            else if (is_folder(path)) {
                if (lower(utf8(path.filename())) != "props") add_packed_files(mod, path, files);  // see find_props
            }
            else if (is_file(path) && is_packed_name(utf8(path.filename()))) files.push_back(path);
        }
    }
};

}  // namespace

ModFolders scan_mod_folders(const fs::path& modloader, const DiscFile& disc) {
    std::vector<fs::path> folders;
    const fs::path characters = modloader / "Characters";
    std::error_code error;
    for (fs::directory_iterator it(characters, error), end; !error && it != end; it.increment(error))
        if (is_folder(it->path())) folders.push_back(it->path());
    std::ranges::sort(folders, {}, [](const fs::path& folder) { return lower(utf8(folder.filename())); });

    Scanner scanner(modloader, disc);
    for (const fs::path& folder : folders) scanner.folder(folder, characters);
    for (const Package& package : find_packages(modloader))
        if (package.replaced_by.empty()) scanner.folder(package.folder, package.folder.parent_path());
    scanner.overrides();
    scanner.choose_replacements();
    return std::move(scanner.result);
}

}  // namespace rb2::modloader
