#include "character_registry.h"

#include <algorithm>
#include <set>

namespace rb2::modloader {
namespace {

constexpr uint32_t kBaseCharacters = 100;  // 0 to 99 belong to the base game

// Some of the original's checks cannot fail here, because the readers and the folder check already refused such mods.
class Registrar {
public:
    CharacterRegistry result;

    void edit(const AcceptedMod& mod) {
        const uint32_t id = *mod.manifest.character.requested_id;
        const auto forms = forms_of(mod, id);
        std::set<uint32_t> numbers;
        for (uint32_t index = 0; index < forms.size(); ++index) {
            const auto form = std::ranges::find(forms, index, &RegisteredForm::index);
            if (form == forms.end()) return reject(mod, "retail native family form indices must be contiguous from zero");
            if (!numbers.insert(form->number).second || std::ranges::any_of(result.forms, [&](const RegisteredForm& other) { return other.number == form->number && other.character != id; }))
                return reject(mod, "retail native family contains a duplicate concrete ID");
        }
        if (source_of(mod, id) >= kBaseCharacters) return reject(mod, "retail definition clone_from_id must be in 0..99");
        std::erase_if(result.forms, [&](const RegisteredForm& form) { return form.character == id; });
        result.forms.insert(result.forms.end(), forms.begin(), forms.end());
        result.edited[id].push_back(&mod);
    }

    void add(const AcceptedMod& mod) {
        const uint32_t id = *mod.manifest.character.requested_id;
        if (exists(id) || is_form(id)) return reject(mod, "requested runtime ID already exists");
        auto forms = forms_of(mod, id);
        if (forms.empty() && mod.manifest.character.form_id.value_or(0) != 0) return reject(mod, "add-on base form must use native form ID zero");
        std::set<uint32_t> numbers;
        for (const RegisteredForm& form : forms)
            if (!numbers.insert(form.number).second || is_form(form.number)) return reject(mod, "add-on forms contain a duplicate or invalid native/concrete ID");
        const uint32_t source = source_of(mod, id);
        if (source != id && !exists(source)) return reject(mod, "inherited resource source runtime ID does not exist");
        if (forms.empty()) forms.push_back({id, 0, id, &mod});
        result.forms.insert(result.forms.end(), forms.begin(), forms.end());
        result.added[id] = &mod;
    }

    void transformation(const AcceptedMod& mod) {
        const ManifestCharacter& character = mod.manifest.character;
        const std::pair key(*character.base_character_id, *character.form_id);
        if (!exists(key.first)) return reject(mod, "transformation base character does not exist");
        if (key.second == 0) return reject(mod, "transformation form 0 is reserved for the base form");
        if (!result.transformations.emplace(key, &mod).second) return reject(mod, "character form is already registered");
        if (result.added.contains(key.first)) result.forms.push_back({key.first, key.second, key.first, &mod});
    }

    void costume(const AcceptedMod& mod) {
        const ManifestCharacter& character = mod.manifest.character;
        const std::tuple key(*character.base_character_id, *character.form_id, *character.costume_id);
        if (!exists(std::get<0>(key))) return reject(mod, "costume base character does not exist");
        if (!result.costumes.emplace(key, &mod).second) reject(mod, "character costume is already registered");
    }

    // Edited base game characters may turn into anyone.
    void check_transformers() {
        for (RegisteredForm& form : result.forms) {
            if (!form.transformer || form.character < kBaseCharacters) continue;
            const bool stays = std::ranges::all_of(form.transformer->branches, [&](const TransformBranch& branch) {
                const auto target = std::ranges::find(result.forms, branch.destination_id, &RegisteredForm::number);
                return branch.destination_id != form.number && target != result.forms.end() && target->character == form.character;
            });
            if (stays) continue;
            form.transformer = nullptr;
            reject(*form.mod, "native transformer branch leaves its declared form family");
        }
    }

private:
    void reject(const AcceptedMod& mod, const char* message) { result.diagnostics.push_back({"registry_rejected", mod.manifest.id, message, {}}); }
    bool exists(uint32_t id) const { return id < kBaseCharacters || result.added.contains(id); }
    bool is_form(uint32_t number) const { return std::ranges::find(result.forms, number, &RegisteredForm::number) != result.forms.end(); }

    // The character the mod starts from; itself when it names none.
    static uint32_t source_of(const AcceptedMod& mod, uint32_t id) {
        if (mod.sources && mod.sources->extends) return *mod.sources->extends;
        return mod.manifest.character.clone_from_id.value_or(id);
    }

    // Version 2 counts forms from 0 and gives them no number of their own, so all of them get the character's.
    // As in the original, a version 2 character with several forms is therefore always refused.
    static std::vector<RegisteredForm> forms_of(const AcceptedMod& mod, uint32_t id) {
        std::vector<RegisteredForm> forms;
        if (!mod.config) return forms;
        for (const Form& form : mod.config->forms) {
            const Transformer* transformer = form.transformer ? &*form.transformer : nullptr;
            if (mod.config->schema_version == 2) forms.push_back({id, form.id, id, &mod, transformer});
            else forms.push_back({id, uint32_t(forms.size()), form.id ? form.id : id, &mod, transformer});
        }
        return forms;
    }
};

}  // namespace

CharacterRegistry register_characters(const std::vector<AcceptedMod>& mods) {
    std::vector<const AcceptedMod*> edits;
    for (const AcceptedMod& mod : mods)
        if (mod.manifest.kind == ModKind::Override && mod.manifest.character.requested_id && *mod.manifest.character.requested_id < kBaseCharacters) edits.push_back(&mod);
    std::ranges::stable_sort(edits, {}, [](const AcceptedMod* mod) { return std::tie(mod->manifest.priority, mod->manifest.id); });

    Registrar registrar;
    for (const AcceptedMod* mod : edits) registrar.edit(*mod);
    // Priority only counts for edits; everything else is first come, first served.
    const auto each = [&](ModKind kind, void (Registrar::*take)(const AcceptedMod&)) {
        for (const AcceptedMod& mod : mods)
            if (mod.manifest.kind == kind) (registrar.*take)(mod);
    };
    each(ModKind::Addon, &Registrar::add);
    each(ModKind::Transformation, &Registrar::transformation);
    each(ModKind::Costume, &Registrar::costume);
    registrar.check_transformers();
    return std::move(registrar.result);
}

}  // namespace rb2::modloader
