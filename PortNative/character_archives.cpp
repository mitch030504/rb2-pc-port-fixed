#include "character_archives.h"

#include <algorithm>
#include <map>
#include <set>
#include <tuple>

#include "paths.h"

namespace rb2::modloader {
namespace {

namespace fs = std::filesystem;

// All files below a folder, without following links, in the order Windows lists them.
void add_files(const fs::path& folder, std::vector<fs::path>& files) {
    std::vector<std::pair<std::string, fs::path>> entries;
    for (const auto& entry : fs::directory_iterator(folder, fs::directory_options::skip_permission_denied)) {
        std::string key = utf8(entry.path().filename());
        for (char& c : key)
            if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
        entries.emplace_back(std::move(key), entry.path());
    }
    std::ranges::sort(entries);
    for (const auto& [key, path] : entries) {
        if (is_link(path)) continue;
        if (is_folder(path)) add_files(path, files);
        else if (is_file(path)) files.push_back(path);
    }
}

// Runs one of the PrepareFiles; `path` is the file to name if it fails.
template <class Prepare, class... Rest>
void prepare_or_throw(const char* status, const Prepare& prepare, fs::path& path, Rest&&... rest) {
    try {
        prepare(path, rest...);
    } catch (const std::runtime_error& error) {
        throw SourceError(status, error.what(), path);
    }
}

class FormArchives {
public:
    FormArchives(const CharacterConfig& config, const CharacterSources& sources, size_t index, const PrepareFiles& prepare, CharacterArchives& result)
        : prepare_(prepare), index_(index), sources_(sources), form_(config.forms[index]), own_(sources.forms[index]), result_(result),
          number_(config.schema_version == 2 ? config.id : form_.id) {}

    void model(const fs::path& mod) {
        if (!own_.model.local) return;
        const fs::path& folder = *own_.model.local;
        if (!is_own_folder(folder, mod)) throw SourceError("invalid_character_form_model", "local form model directory is missing or unsafe", folder);
        std::set<std::tuple<uint32_t, bool, Component>> found;
        each_archive(folder, [&](const AssetName& name, fs::path& path) {
            if (name.kind != AssetKind::Model || std::ranges::find(form_.costumes, *name.costume) == form_.costumes.end()) return false;
            prepare_or_throw("ps3_form_asset_rejected", prepare_.model, path, index_);
            if (!found.emplace(*name.costume, name.damaged, name.component).second)
                throw SourceError("duplicate_character_form_model", "a form contains two files for the same costume/damage/component stream", path);
            return true;
        });
        std::set<std::tuple<uint32_t, bool, Component>> wanted;
        for (uint32_t costume : form_.costumes)
            for (bool damaged : {false, true})
                if (!damaged || std::ranges::any_of(found, [&](const auto& key) { return std::get<0>(key) == costume && std::get<1>(key); }))
                    for (Component component : {Component::I, Component::S, Component::V}) wanted.emplace(costume, damaged, component);
        for (const auto& [costume, damaged, component] : found)
            if (damaged) damaged_costumes.insert(costume);
        if (found != wanted)
            throw SourceError("incomplete_character_form_model",
                              "each form/costume requires normal I/S/V streams; a declared damaged costume also requires a complete damaged I/S/V triplet", folder);
    }

    void moveset() {
        const auto& folder = part(&PartSources::moveset).local;
        if (!folder || own_.moveset.base) return;
        if (!first(own_.parameters.base, sources_.character.parameters.base, sources_.extends))
            throw SourceError("invalid_local_character_layout_source", "local moveset requires a retail parameters source below 100", *folder);
        const size_t before = result_.archives.size();
        std::set<AssetKind> found;
        each_archive(*folder, [&](const AssetName& name, fs::path& path) {
            if (name.kind != AssetKind::Operation && name.kind != AssetKind::Effect) return false;
            if (!found.insert(name.kind).second) throw SourceError("duplicate_local_character_archive", "local resource contract contains a duplicate archive", path);
            return true;
        });
        fs::path *operation = added(before, AssetKind::Operation), *pixels = added(before, AssetKind::Effect, Component::V);
        if (operation && pixels) prepare_or_throw("ps3_local_moveset_rejected", prepare_.moveset, *operation, *pixels, index_);
        if (found.size() != 2) throw SourceError("incomplete_local_moveset_archives", "local moveset requires operate_character M and effect_chara V", *folder);
    }

    void attacks(const fs::path& mod) {  // attack_root of mod.toml was not looked at before
        const auto& folder = part(&PartSources::attacks).local;
        if (!folder) return;
        if (!is_own_folder(*folder, mod)) throw SourceError("invalid_local_character_archives", "local attack directory is missing or unsafe", *folder);
        const PartSources& character = sources_.character;
        if (!first(own_.attacks.base, own_.moveset.base, character.attacks.base, character.moveset.base, sources_.extends))
            throw SourceError("invalid_local_character_layout_source", "local attacks require a retail attack-parameter source below 100", *folder);
        const size_t before = result_.archives.size();
        std::set<std::tuple<uint32_t, AssetKind, Component>> found, wanted;
        std::set<uint32_t> ids;
        each_archive(*folder, [&](const AssetName& name, fs::path& path) {
            if (name.kind != AssetKind::BlastOperation && name.kind != AssetKind::BlastEffect) return false;
            if (!found.emplace(*name.attack, name.kind, name.component).second)
                throw SourceError("duplicate_local_character_archive", "local resource contract contains a duplicate archive", path);
            ids.insert(*name.attack);
            return true;
        });
        if (found.empty()) return;  // everything comes from the base game
        for (uint32_t id : ids) {
            fs::path *operation = added(before, AssetKind::BlastOperation, {}, id), *ioram = added(before, AssetKind::BlastEffect, Component::I, id),
                     *pixels = added(before, AssetKind::BlastEffect, Component::V, id);
            if (operation && ioram && pixels) prepare_or_throw("ps3_local_blast_rejected", prepare_.attack, *operation, *ioram, *pixels, index_, id);
        }
        for (const Preset& preset : form_.presets) ids.insert(preset.skills.begin(), preset.skills.end());
        if (form_.presets.empty())
            for (uint32_t id = 0; id < 14; ++id) ids.insert(id);
        for (uint32_t id : ids) {
            if (id > 27) throw SourceError("invalid_local_attack_id", "local battle attack IDs must be in the proven 0..27 domain", *folder);
            wanted.emplace(id, AssetKind::BlastOperation, Component::None);
            wanted.emplace(id, AssetKind::BlastEffect, Component::I);
            wanted.emplace(id, AssetKind::BlastEffect, Component::V);
        }
        if (found != wanted)
            throw SourceError("incomplete_local_attack_archives",
                              "each declared local attack requires one complete operation/I/V triplet; packages without native presets retain the retail 0..13 completeness rule", *folder);
    }

    void reaction() {
        const auto& folder = part(&PartSources::reaction).local;
        if (!folder) return;
        std::set<std::string> found;
        each_archive(*folder, [&](const AssetName& name, fs::path& path) {
            if (name.kind != AssetKind::Reaction) return false;
            if (!found.insert(name.language).second) throw SourceError("duplicate_local_reaction_archive", "each form may provide one reaction package per language", path);
            return true;
        });
        if (found.empty()) throw SourceError("incomplete_local_reaction_archives", "local reaction directory contains no se_chara_<language>_<form-id>_m.pak", *folder);
    }

    void aura() {
        const auto& folder = part(&PartSources::aura).local;
        if (!folder) return;
        std::set<Component> found;
        each_archive(*folder, [&](const AssetName& name, fs::path& path) {
            if (name.kind != AssetKind::Aura) return false;
            if (!found.insert(name.component).second) throw SourceError("duplicate_local_aura_archive", "each form may provide one M and one V aura package", path);
            return true;
        });
        if (found.size() != 2) throw SourceError("incomplete_local_aura_archives", "local aura requires effect_aura_type_<concrete-id>_m/v.pak", *folder);
    }

    void voice() {
        const auto& folder = part(&PartSources::voice).local;
        if (!folder) return;
        std::set<std::string> found;
        for (const fs::path& path : files(*folder)) {
            if (lower(utf8(path.extension())) != ".adx") continue;
            std::string name = game_name(without_index(utf8(path.stem())));
            if (!found.insert(name).second) throw SourceError("duplicate_local_voice_archive", "each form may provide one local ADX per Sound archive name", path);
            result_.voices.push_back({form_.id, std::move(name), path});
        }
        if (found.empty()) throw SourceError("incomplete_local_voice_archives", "local voice directory contains no ADX files", *folder);
    }

    std::set<uint32_t> damaged_costumes;  // set by model()

    const Form& form() const { return form_; }
    uint32_t number() const { return number_; }
    fs::path model_folder(const fs::path& mod) const { return own_.model.local.value_or(mod); }

private:
    const PrepareFiles& prepare_;
    size_t index_;  // the form's place in the list
    const CharacterSources& sources_;
    const Form& form_;
    const PartSources& own_;
    CharacterArchives& result_;
    uint32_t number_;  // the one in the file names

    template <class... Rest>
    static std::optional<uint32_t> first(const std::optional<uint32_t>& value, const Rest&... rest) {
        if constexpr (sizeof...(rest) == 0) return value;
        else return value ? value : first(rest...);
    }

    // The form's own folder, or else the character's. As in the original, naming a base game part in a form does not
    // switch off the character's folder; only moveset() does that.
    const PartSource& part(PartSource PartSources::*member) const {
        const PartSource& own = own_.*member;
        return own.local ? own : sources_.character.*member;
    }

    static std::vector<fs::path> files(const fs::path& folder) {
        std::vector<fs::path> result;
        try {
            add_files(folder, result);
        } catch (const fs::filesystem_error& error) {
            throw SourceError("local_character_archive_scan_failed", error.code().message(), folder);
        }
        return result;
    }

    // The path of an archive found since there were `before`.
    fs::path* added(size_t before, AssetKind kind, std::optional<Component> component = {}, std::optional<uint32_t> attack = {}) {
        for (size_t i = before; i < result_.archives.size(); ++i) {
            const AssetName& name = result_.archives[i].name;
            if (name.kind == kind && (!component || name.component == *component) && name.attack == attack) return &result_.archives[i].path;
        }
        return nullptr;
    }

    void each_archive(const fs::path& folder, const std::function<bool(const AssetName&, fs::path&)>& take) {
        for (fs::path& path : files(folder)) {
            const std::string file = utf8(path.filename());
            const auto name = is_packed_name(file) ? parse_asset_name(file) : std::nullopt;
            if (name && name->number == number_ && take(*name, path)) result_.archives.push_back({form_.id, *name, path});
        }
    }
};

bool contains(const std::vector<uint32_t>& list, uint32_t value) { return std::ranges::find(list, value) != list.end(); }

// Whatever a form can turn into must have the costume it wears, or costume 1, and that one damaged if it can be damaged.
void check_transformations(std::vector<FormArchives>& forms, const fs::path& mod) {
    std::vector<const FormArchives*> sorted;
    for (const FormArchives& form : forms) sorted.push_back(&form);
    std::ranges::stable_sort(sorted, {}, [](const FormArchives* form) { return form->form().id; });
    for (size_t i = 0; i < sorted.size(); ++i) {
        const FormArchives& source = *sorted[i];
        std::vector<uint32_t> destinations;
        const auto add = [&](uint32_t number) {
            if (destinations.size() < 4 && number != source.number() && !contains(destinations, number)) destinations.push_back(number);
        };
        if (source.form().transformer) {
            for (const TransformBranch& branch : source.form().transformer->branches) add(branch.destination_id);
        } else {
            add(sorted[0]->number());
            for (size_t next = i + 1; next < sorted.size(); ++next) add(sorted[next]->number());
        }
        for (uint32_t number : destinations) {
            const auto found = std::ranges::find(forms, number, &FormArchives::number);
            if (found == forms.end()) continue;
            const std::vector<uint32_t>& costumes = found->form().costumes;
            const std::string start = "a transformation from form " + std::to_string(source.number());
            for (uint32_t costume : source.form().costumes)
                if (!contains(costumes, costume) && !contains(costumes, 1))
                    throw SourceError("incompatible_costume_transformation", start + " preserves costume " + std::to_string(costume) + " into form " + std::to_string(number) +
                                      ", but the destination declares neither that costume nor Costume 1 fallback", found->model_folder(mod));
            for (uint32_t costume : source.damaged_costumes) {
                const uint32_t worn = contains(costumes, costume) ? costume : 1;
                if (!found->damaged_costumes.contains(worn))
                    throw SourceError("incompatible_damage_transformation", start + " can preserve damaged costume " + std::to_string(worn) + " into form " + std::to_string(number) +
                                      ", but the destination has no complete damaged I/S/V triplet", found->model_folder(mod));
            }
        }
    }
}

}  // namespace

CharacterArchives find_archives(const CharacterConfig& config, const CharacterSources& sources, const fs::path& folder, const PrepareFiles& prepare) {
    CharacterArchives result;
    std::vector<FormArchives> forms;
    for (size_t i = 0; i < config.forms.size(); ++i) {
        FormArchives& form = forms.emplace_back(config, sources, i, prepare, result);
        form.model(folder);
        form.moveset();
        form.attacks(folder);
        form.reaction();
        form.aura();
        form.voice();
    }
    check_transformations(forms, folder);
    return result;
}

std::vector<LocalArchive> find_independent_archives(const fs::path& folder, uint32_t id, const std::vector<uint32_t>& costumes, const PrepareFile& prepare) {
    const auto missing = [&](const std::string& what) { return SourceError("incomplete_native_package", "independent package is inactive: " + what, folder); };
    if (is_link(folder) || !is_folder(folder)) throw missing("package directory");
    std::vector<fs::path> files;
    try {
        add_files(folder, files);
    } catch (const fs::filesystem_error& error) {
        throw missing(error.code().message());
    }

    std::map<std::string, LocalArchive> found;
    std::set<uint32_t> worn, damaged, attacks;
    // The kinds are numbered as in AssetKind; the text is what the game writes for a duplicate.
    const auto key = [&](AssetKind kind, uint32_t costume, uint32_t attack, bool broken, Component component, const std::string& language = "") {
        std::string text;
        for (uint32_t part : {uint32_t(kind), id, costume, attack, uint32_t(broken), uint32_t(component)}) text += std::to_string(part) + ":";
        return text + language;
    };
    for (const fs::path& path : files) {
        const auto name = parse_asset_name(utf8(path.filename()));
        if (!name || name->number != id) continue;
        const std::string text = key(name->kind, name->costume.value_or(0), name->attack.value_or(0), name->damaged, name->component, name->language);
        if (!found.try_emplace(text, id, *name, path).second) throw missing("duplicate " + text);
        if (name->costume) worn.insert(*name->costume);
        if (name->costume && name->damaged) damaged.insert(*name->costume);
        if (name->attack) attacks.insert(*name->attack);
    }

    const auto need = [&](AssetKind kind, const std::string& what, Component component, uint32_t costume = 0, uint32_t attack = 0, bool broken = false) {
        if (!found.contains(key(kind, costume, attack, broken, component)))
            throw missing(what + (component == Component::None ? "" : std::string(" stream ") + " isvm"[int(component)]));
    };
    if (worn.empty()) throw missing("model costume");
    for (uint32_t costume : worn)
        for (Component component : {Component::I, Component::S, Component::V}) {
            const std::string what = "model costume " + std::to_string(costume);
            need(AssetKind::Model, what, component, costume);
            if (damaged.contains(costume)) need(AssetKind::Model, what + " damaged", component, costume, 0, true);
        }
    need(AssetKind::Face, "portrait", Component::S);
    need(AssetKind::Face, "portrait", Component::V);
    need(AssetKind::Operation, "moveset", Component::M);
    need(AssetKind::Effect, "character_effect", Component::V);
    if (attacks.empty()) throw missing("blast resources");
    for (uint32_t attack : attacks) {
        const std::string what = std::string(" blast ") + (attack < 10 ? "0" : "") + std::to_string(attack);
        need(AssetKind::BlastOperation, "blast_operation" + what, Component::None, 0, attack);
        need(AssetKind::BlastEffect, "blast_effect" + what, Component::I, 0, attack);
        need(AssetKind::BlastEffect, "blast_effect" + what, Component::V, 0, attack);
    }
    if (worn != std::set(costumes.begin(), costumes.end()))
        throw SourceError("native_costume_inventory_mismatch", "physical costume files differ from character.costumes", folder);
    std::vector<LocalArchive> result;
    for (auto& [text, archive] : found) {
        prepare_or_throw("ps3_native_asset_rejected", prepare, archive.path, 0);
        result.push_back(std::move(archive));
    }
    return result;
}

}  // namespace rb2::modloader
