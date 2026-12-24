#include "added_characters.h"

#include <algorithm>
#include <bit>
#include <cstdio>
#include <functional>
#include <iterator>
#include <map>
#include <stdexcept>
#include <string_view>

#include "asset_name.h"
#include "mod_file.h"
#include "paths.h"
#include "png.h"
#include "ps3_convert.h"
#include "third_party/nlohmann/json.hpp"

namespace rb2::modloader {
namespace {

namespace fs = std::filesystem;
using Part = PartSource PartSources::*;

constexpr uint32_t kBaseCharacters = 100;
constexpr uint8_t kNobody = 100;
constexpr size_t kDefinitionRow = 56, kParameterRow = 148, kTransformerRow = 33, kSpecialRow = 92, kCancelRow = 64;

const Form* config_of(const AddedForm& added) {
    const auto& config = added.form->mod->config;
    return config && added.form->index < config->forms.size() ? &config->forms[added.form->index] : nullptr;
}

// What the form names itself, or else what the character names.
const PartSource* part_of(const AddedForm& added, Part part) {
    const auto& sources = added.form->mod->sources;
    if (!sources) return nullptr;
    if (added.form->index < sources->forms.size()) {
        const PartSource& own = sources->forms[added.form->index].*part;
        if (own.base || own.local) return &own;
    }
    const PartSource& character = sources->character.*part;
    return character.base || character.local ? &character : nullptr;
}

uint32_t base_of(const AddedForm& added, std::initializer_list<Part> parts) {
    for (const Part part : parts)
        if (const PartSource* source = part_of(added, part); source && source->base && !source->aura_type) return *source->base;
    return added.donor;
}

PackedFile::Part& part_named(PackedFile& file, const std::string& start, size_t size = 0) {
    for (auto& part : file.parts)
        if (part.name.starts_with(start) && (!size || part.data.size() == size)) return part;
    throw std::runtime_error("the game's file has no " + start);
}

// Makes room for all numbers up to kLast. The rows of numbers that nobody has are copies of the first one.
void grow(Bytes& table, size_t row) {
    for (size_t i = table.size() / row; i <= AddedCharacters::kLast; ++i) table.insert(table.end(), table.begin(), table.begin() + ptrdiff_t(row));
}
void set_row(Bytes& table, size_t row, uint32_t to, const Bytes& from, uint32_t number) {
    std::copy_n(from.begin() + ptrdiff_t(number * row), row, table.begin() + ptrdiff_t(to * row));
}

// The game's texts: UTF-16 with a mark in front and a zero behind.
void put_name(Bytes& table, size_t at, const std::string& name, size_t size = AddedCharacters::kNameSize) {
    const std::u16string wide = from_utf8(name).u16string();
    size_t place = at;
    const auto put = [&](char16_t c) { table[place++] = uint8_t(c), table[place++] = uint8_t(c >> 8); };
    put(0xFEFF);
    for (const char16_t c : wide.substr(0, size / 2 - 2)) put(c);
}

// The names for a character's parameters in .json.
const std::vector<RowField>& parameter_fields() {
    static const auto all = [] {
        using enum RowField::Type;
        std::vector<RowField> made = {
            {"health", 0, kU32}, {"height", 4, kFloat}, {"camera_cutscene", 4, kFloat}, {"camera_height", 8, kFloat}, {"camera_idle", 8, kFloat}, {"hit_box", 12, kFloat},
            {"effect_scale", 16, kFloat}, {"aura_idle", 28, kFloat}, {"aura_dash", 32, kFloat}, {"aura_charge", 36, kFloat}, {"lightning_size", 44, kU8}, {"lightning_color", 45, kU8},
            {"glow", 115, kU8}, {"glow_lightning", 115, kU8}, {"voice_profile", 140, kU8}, {"attack_pursuit_profile", 141, kU8}};
        for (uint32_t i = 0; i < 8; ++i) made.push_back({"damage_costume_" + std::to_string(i), 20 + i, kU8}), made.push_back({"costume_tint_" + std::to_string(i), 116 + i * 4, kU32});
        return made;
    }();
    return all;
}

const std::vector<RowField>& loadout_fields() {
    using enum RowField::Type;
    static const std::vector<RowField> all = {{"aura_type", 3, kU8}, {"blast_up", 7, kU8}, {"blast_right", 11, kU8}, {"blast_down", 15, kU8}, {"blast_left", 19, kU8}, {"blast_push", 23, kU8}};
    return all;
}

const std::vector<RowField>& move_list_fields() {
    static const auto all = [] {
        std::vector<RowField> made;
        for (uint32_t i = 0; i < 14; ++i)
            for (const uint32_t part : {0, 1}) made.push_back({"attack_" + std::string(i < 10 ? "0" : "") + std::to_string(i) + (part ? "_description_id" : "_name_id"), i * 4 + part * 2, RowField::kU16});
        return made;
    }();
    return all;
}

bool is_utf8(const std::string& text) {
    try {
        return !from_utf8(text).u16string().empty();
    } catch (const std::exception&) {
        return false;
    }
}

std::string three_digits(uint32_t number) {
    const std::string text = std::to_string(number);
    return std::string(text.size() < 3 ? 3 - text.size() : 0, '0') + text;
}

}  // namespace

AddedCharacters::AddedCharacters(const CharacterRegistry& registry) {
    std::vector<std::pair<uint32_t, const AcceptedMod*>> characters(registry.added.begin(), registry.added.end());
    // A base game character that a mod changes keeps its rows and gets the mod's values; what the mod adds to it are forms like any others.
    for (const auto& [id, mods] : registry.edited) characters.emplace_back(id, mods.back());
    for (const auto& [id, mod] : characters) {
        std::vector<const RegisteredForm*> own;
        for (const RegisteredForm& form : registry.forms)
            if (form.character == id && form.mod == mod) {
                if (form.number >= kBaseCharacters || id >= kBaseCharacters) own.push_back(&form);
                else edited_.push_back({form.number, form.number, form.number, form.number, {}, {}, &form});
            }
        if (own.size() > kLast + 1 - kFirst - forms_.size()) {
            diagnostics_.push_back({"added_character_skipped", mod->manifest.id, "the game has room for 27 added forms", mod->folder});
            continue;
        }
        if (id < kBaseCharacters && std::ranges::none_of(registry.forms, [&](const RegisteredForm& form) { return form.mod == mod; })) {
            bare_.push_back({id, 0, id, mod});  // it has no list of forms
            edited_.push_back({id, id, id, id, {}, {}, &bare_.back()});
        }
        if (own.empty()) continue;
        const size_t first = forms_.size();
        for (const RegisteredForm* form : own) {
            AddedForm added{uint32_t(kFirst + forms_.size()), 0, 0, 0, mod->config ? mod->config->name : mod->manifest.name, {}, form};
            if (const Form* config = config_of(added); config && (own.size() > 1 || id < kBaseCharacters)) added.form_name = config->name;
            if (const Form* config = config_of(added)) added.first_game = config->select_tab == "RB1";
            forms_.push_back(added);
        }
        // All forms are in the menus with the same character.
        AddedForm& start = forms_[first];
        const auto from = mod->sources ? mod->sources->extends : mod->manifest.character.clone_from_id;
        const uint32_t donor = id < kBaseCharacters ? id : from.value_or(base_of(start, {&PartSources::parameters, &PartSources::moveset, &PartSources::model}));
        for (size_t i = first; i < forms_.size(); ++i) {
            forms_[i].donor = donor < kBaseCharacters ? donor : 0;
            const uint32_t icon = base_of(forms_[i], {&PartSources::hud, &PartSources::character_select, &PartSources::model});
            forms_[i].icon = icon < kBaseCharacters ? icon : forms_[i].donor;
            const uint32_t attacks = base_of(forms_[i], {&PartSources::attacks, &PartSources::moveset});
            forms_[i].attacks = attacks < kBaseCharacters ? attacks : forms_[i].donor;
        }
    }
    for (const auto* list : {&edited_, &forms_})
        for (const AddedForm& form : *list) read_attack_names(form), read_extras(form), read_pictures(form);
}

uint8_t AddedCharacters::number_in_game(uint32_t in_mod) const {
    for (const AddedForm& form : forms_)
        if (form.form->number == in_mod) return uint8_t(form.id);
    return in_mod < kBaseCharacters ? uint8_t(in_mod) : kNobody;
}

std::string AddedCharacters::costume_text(uint32_t id, uint32_t costume, std::map<uint32_t, std::string> Form::*texts) const {
    for (const auto* list : {&forms_, &edited_})
        for (const AddedForm& added : *list)
            if (const Form* const form = added.id == id && added.form ? config_of(added) : nullptr)
                if (const auto text = (form->*texts).find(costume); text != (form->*texts).end()) return text->second;
    return {};
}
std::string AddedCharacters::costume_name(uint32_t id, uint32_t costume) const { return costume_text(id, costume, &Form::costume_names); }
bool AddedCharacters::first_game_shaders(uint32_t id, uint32_t costume) const { return costume_text(id, costume, &Form::costume_shaders).starts_with("rb1"); }

const FormExtras* AddedCharacters::extras(uint32_t id) const {
    const auto found = std::ranges::find(extras_, id, &FormExtras::id);
    return found == extras_.end() ? nullptr : &*found;
}

// Forms/<number>_<name>, and for all forms the mod's folder.
// A row from <name>.json or .bin of the form or its mod. Returns whether there was one.
bool AddedCharacters::change_row(const AddedForm& added, const std::string& name, Bytes& table, size_t at, std::span<const uint8_t> game, size_t size, std::span<const RowField> fields, uint32_t source) {
    for (const fs::path& folder : folders_of(added))
        for (const char* end : {".json", ".bin"}) {
            const fs::path file = folder / (name + end);
            if (!is_own_file(file, added.form->mod->folder)) continue;
            try {
                std::ranges::copy(read_row(file, game, size, fields, source), table.begin() + ptrdiff_t(at));
                return true;
            } catch (const std::exception& error) {
                diagnostics_.push_back({"form_file_ignored", added.form->mod->manifest.id, error.what(), file});
                return false;
            }
        }
    return false;
}

std::vector<fs::path> AddedCharacters::folders_of(const AddedForm& added) const {
    std::vector<fs::path> folders;
    std::error_code error;
    for (const auto& entry : fs::directory_iterator(added.form->mod->folder / "Forms", error))
        if (utf8(entry.path().filename()).starts_with(std::to_string(added.form->number) + "_")) folders.push_back(entry.path());
    folders.push_back(added.form->mod->folder);
    return folders;
}

// CharacterSelect/<name of the game's picture>.png with the mod's number: "chara_up_chips_l_304.png".
void AddedCharacters::read_pictures(const AddedForm& added) {
    struct Kind {
        const char *file, *picture;  // what the names begin with, of the game's file and of the picture in it
        uint32_t width, height;
    };
    constexpr Kind kinds[] = {{"chara_up_chips_l_", "chara_up_chips_l_", 1024, 1024}, {"chara_up_chips_r_", "chara_up_chips_r_", 1024, 1024},
                              {"versus_chara_", "versus_chara_", 128, 512}, {"character_face_", "character_face_", 128, 128}, {"character_face_", "sc_chara_", 128, 128}};
    const fs::path& mod = added.form->mod->folder;
    for (const Kind& kind : kinds) {
        if (std::ranges::any_of(pictures_, [&](const OwnPicture& own) { return own.id == added.id && own.prefix == kind.file; })) continue;
        for (const fs::path& folder : folders_of(added)) {
            const fs::path file = folder / "CharacterSelect" / (kind.picture + three_digits(added.form->number) + ".png");
            if (!is_own_file(file, mod)) continue;
            pictures_.push_back({added.id, kind.file, kind.width, kind.height, file, {}});
            break;
        }
    }
}

void AddedCharacters::convert_pictures(const fs::path& cache) {
    for (OwnPicture& own : pictures_) try {
            const std::string name = own.prefix + std::to_string(own.id);
            const Bytes rows = read_png(own.picture, own.width, own.height);
            Bytes tiled(rows.size());
            for (uint32_t y = 0; y < own.height; ++y)
                for (uint32_t x = 0; x < own.width; ++x) std::copy_n(rows.begin() + (size_t(y) * own.width + x) * 4, 4, tiled.begin() + tiled_offset(x, y, own.width, 2));
            PackedFile file{1, 4096, {{{}, name + ".vram", std::move(tiled)}}};
            const Bytes bytes = pack(file);
            fs::create_directories(cache);
            const fs::path path = cache / (name + "_v.pak");
            ModFileWriter out(path, ModFile(own.picture).encrypted(), bytes.size());
            if (!out.write(bytes.data(), bytes.size()) || !out.close()) throw std::runtime_error("cannot write " + utf8(path));
            own.pixels = path;
        } catch (const std::exception& e) {
            diagnostics_.push_back({"picture_ignored", utf8(own.picture.filename()), e.what(), own.picture});
        }
}

void AddedCharacters::read_extras(const AddedForm& added) {
    using nlohmann::json;
    const AcceptedMod& mod = *added.form->mod;
    const std::vector<fs::path> folders = folders_of(added);

    FormExtras extras{added.id};
    bool any = false;
    const auto read = [&](const char* name, const std::function<void(const json&, FormExtras&)>& take) {
        for (const fs::path& folder : folders) {
            const fs::path file = folder / name;
            if (!is_own_file(file, mod.folder)) continue;
            try {
                std::istringstream stream = open_mod_file(file);
                FormExtras more = extras;
                take(json::parse(stream), more);
                extras = std::move(more), any = true;
            } catch (const std::exception& e) {
                if (std::ranges::find(diagnostics_, file, &Diagnostic::path) == diagnostics_.end()) diagnostics_.push_back({"form_file_ignored", mod.manifest.id, e.what(), file});
            }
            return;
        }
    };
    const auto whole = [](const json& value, int64_t from, int64_t to) {
        if (!value.is_number_integer() || value.get<int64_t>() < from || value.get<int64_t>() > to) throw std::runtime_error("a number is missing or does not fit");
        return value.get<int64_t>();
    };
    read("sounds.json", [&](const json& root, FormExtras& to) {
        constexpr size_t kEffects = 12;
        if (root.contains("transformation_sounds")) {
            if (root["transformation_sounds"].size() > kEffects) throw std::runtime_error("transformation_sounds has more than 12 numbers");
            for (const json& sound : root["transformation_sounds"]) to.transformation_sounds.push_back(int32_t(whole(sound, INT32_MIN, 11)));
        } else if (root.contains("transformation_sound")) to.transformation_sounds.assign(kEffects, int32_t(whole(root["transformation_sound"], INT32_MIN, 11)));
        const auto lines = [&](const json& list, std::vector<FormExtras::Line>& lines) {
            for (const json& line : list) {
                const uint32_t opponent = number_in_game(uint32_t(whole(line.at(0), 0, UINT32_MAX)));
                const FormExtras::Line read{opponent, uint32_t(whole(line.at(1), 0, UINT8_MAX)), line.size() > 2 ? uint32_t(whole(line[2], 1, 2)) : 1};
                if (opponent != kNobody) lines.push_back(read);
            }
        };
        if (root.contains("clips"))
            for (const auto& [clip, sound] : root["clips"].items()) {
                if (clip.empty() || clip.size() > 4 || clip.find_first_not_of("0123456789") != std::string::npos) throw std::runtime_error("clips has a name that is not a number");
                to.clip_sounds[uint32_t(std::stoul(clip))] = uint32_t(whole(sound, 0, UINT16_MAX));
            }
        if (!root.contains("interactions")) return;
        const json& interactions = root["interactions"];
        if (interactions.contains("intro")) lines(interactions["intro"], to.intro);
        if (interactions.contains("victory")) lines(interactions["victory"], to.victory);
    });
    read("cancels.json", [&](const json& root, FormExtras& to) {
        const json& sets = root.at("cancel");
        if (sets.size() != kCancelRow / 2) throw std::runtime_error("cancel must have 32 numbers");
        for (const json& set : sets) to.cancels.push_back(uint16_t(whole(set, 0, UINT16_MAX)));
    });
    read("transformation.json", [&](const json& root, FormExtras& to) { to.whole_loop = root.value("whole_loop", false); });
    if (added.form->transformer)
        for (const TransformBranch& branch : added.form->transformer->branches) {
            const auto off = [](const std::optional<bool>& own) { return !own.value_or(true); };
            const FormExtras::Quiet quiet{number_in_game(branch.destination_id), off(branch.start_voice), off(branch.arrival_voice), off(branch.start_face), off(branch.arrival_face)};
            if (quiet.start_voice || quiet.arrival_voice || quiet.start_face || quiet.arrival_face) extras.quiet.push_back(quiet), any = true;
        }
    if (const Form* const form = config_of(added)) {
        if (form->category_mask) extras.rules = *form->category_mask, any = true;
        for (const Preset& preset : form->presets) {
            FormExtras::Preset own{preset.skills};
            for (const auto& item : preset.items)
                if (item && *item < own.items.size() * 32) own.items[*item / 32] |= 1u << (*item % 32);  // more are not the game's
            extras.presets.push_back(own), any = true;
        }
    }
    if (any) extras_.push_back(std::move(extras));
}

// CharacterSelect/SuperAttacks/Skill_<number>_US.txt. The number is that of the attack, or 100 times the character's number more.
void AddedCharacters::read_attack_names(const AddedForm& added) {
    const AcceptedMod& mod = *added.form->mod;
    std::vector<fs::path> folders{mod.folder / "CharacterSelect"};
    if (const PartSource* own = part_of(added, &PartSources::character_select); own && own->local) folders.insert(folders.begin(), *own->local);
    std::map<uint32_t, std::string> names;  // by attack
    for (const fs::path& folder : folders) {
        std::map<uint32_t, std::string> found[2];  // the ones for any character, and for this one
        std::error_code error;
        for (const auto& entry : fs::directory_iterator(folder / "SuperAttacks", error)) {
            const std::string file = lower(utf8(entry.path().filename()));
            unsigned number = 0;
            int end = 0;
            if (std::sscanf(file.c_str(), "skill_%5u_us.txt%n", &number, &end) != 1 || size_t(end) != file.size() || !is_own_file(entry.path(), mod.folder)) continue;
            const bool whole = number >= 100;
            if (whole && number / 100 != added.form->number) continue;
            std::istringstream stream = open_mod_file(entry.path());
            std::string text(256, 0);
            text.resize(size_t(stream.read(text.data(), std::streamsize(text.size())).gcount()));
            if (text.starts_with("\xEF\xBB\xBF")) text.erase(0, 3);
            text = text.substr(0, text.find_first_of(std::string_view("\r\n\0", 3)));
            if (text.empty() || !is_utf8(text)) {
                if (std::ranges::find(diagnostics_, entry.path(), &Diagnostic::path) == diagnostics_.end())
                    diagnostics_.push_back({"attack_name_ignored", mod.manifest.id, "it must be a line of UTF-8 text", entry.path()});
                continue;
            }
            found[whole][number % 100] = text;
        }
        for (auto* const list : {&found[1], &found[0]}) names.merge(*list);
    }
    for (auto& [attack, name] : names) attack_names_.push_back({added.id, attack, std::move(name)});
}

uint32_t AddedCharacters::attack_name(uint32_t id, uint32_t attack) const {
    for (size_t i = 0; i < attack_names_.size(); ++i)
        if (attack_names_[i].id == id && attack_names_[i].attack == attack) return uint32_t(kGameAttackNames + i);
    return 0;
}

void AddedCharacters::extend_attack_names(PackedFile& file) {
    Bytes& screen_data = part_named(file, "battle_screen_main_").data;
    PackedFile screen = read_nested_file(screen_data);
    Bytes& texts_data = part_named(screen, "L_Skill_").data;
    PackedFile texts = read_nested_file(texts_data);
    if (texts.parts.size() != kGameAttackNames) throw std::runtime_error("the game's file has another number of attack names");
    for (const AttackName& own : attack_names_) {
        Bytes text(2 * kNameSize);
        put_name(text, 0, own.name, text.size());
        texts.parts.push_back({{}, "Skill_" + std::to_string(texts.parts.size()), std::move(text)});
    }
    texts_data = pack(texts);
    screen_data = pack(screen);
}

Bytes AddedCharacters::transformer_row(const AddedForm& added) const {
    std::vector<const AddedForm*> family;
    for (const AddedForm& other : forms_)
        if (other.form->character == added.form->character) family.push_back(&other);
    const auto number = [&](uint32_t in_mod) { return number_in_game(in_mod); };

    Bytes row(kTransformerRow, 0);
    row[0] = uint8_t(family.front()->id);
    row[1] = 0;  // effect
    row[2] = kNobody;
    std::fill_n(row.begin() + 3, 4, kNobody);   // turns into; behind it for each of these the ki it costs, the animation and the state
    std::fill_n(row.begin() + 15, 4, 8);        // state: 0 to 2 for a next form, 7 for back to the first, 8 for none
    row[19] = 67, row[20] = kNobody;            // whom it fuses with, and whom that looks like; 67 and 100 stand for nobody
    std::fill_n(row.begin() + 21, 4, kNobody);  // fuses into, with costs and animations behind it
    const Transformer* const transformer = added.form->transformer;
    if (!transformer) {  // back to the first form, and on to the next ones
        size_t slot = 0;
        if (&added != family.front() && added.id != family.front()->id) row[3] = uint8_t(family.front()->id), row[15] = 7, slot = 1;
        uint8_t state = 0;
        for (const AddedForm* other : family)
            if (other->id > added.id && slot < 4) row[3 + slot] = uint8_t(other->id), row[7 + slot] = uint8_t(30 + 10 * state), row[15 + slot] = std::min<uint8_t>(state++, 2), ++slot;
        return row;
    }
    row[1] = uint8_t(transformer->effect.value_or(0));
    if (transformer->partner_id) row[2] = number(*transformer->partner_id);
    size_t next = 0;
    for (const TransformBranch& branch : transformer->branches) {
        const size_t slot = branch.slot.value_or(uint32_t(next));
        if (slot > 3) continue;
        row[3 + slot] = number(branch.destination_id);
        row[7 + slot] = uint8_t(branch.ki_cost);
        row[11 + slot] = uint8_t(branch.animation);
        row[15 + slot] = uint8_t(branch.state);
        next = slot + 1;
    }
    if (transformer->fusion) {
        if (transformer->fusion->trigger_partner_id) row[19] = number(*transformer->fusion->trigger_partner_id);
        if (transformer->fusion->visual_partner_id) row[20] = number(*transformer->fusion->visual_partner_id);
        for (size_t i = 0; i < std::min<size_t>(4, transformer->fusion->branches.size()); ++i) {
            const FusionBranch& branch = transformer->fusion->branches[i];
            row[21 + i] = number(branch.destination_id);
            row[25 + i] = uint8_t(branch.ki_cost);
            row[29 + i] = uint8_t(branch.animation);
        }
    }
    return row;
}

void AddedCharacters::add_transformers(Bytes& table) const {
    grow(table, kTransformerRow);
    for (const AddedForm& added : forms_) set_row(table, kTransformerRow, added.id, transformer_row(added), 0);
    for (const AddedForm& edited : edited_)
        if (edited.form->transformer) set_row(table, kTransformerRow, edited.id, transformer_row(edited), 0);
    // The game compares the partner of a fusion with the first number in the row of who is in the team, which is the first form's.
    for (const auto* list : {&forms_, &edited_})
        for (const AddedForm& form : *list) {
            uint8_t& partner = table[form.id * kTransformerRow + 19];
            partner = partner == kNobody ? 67 : table[partner * kTransformerRow];
        }
}

void AddedCharacters::extend_menu_file(PackedFile& file) {
    auto& packed = part_named(file, "game_resident_param_m");
    PackedFile tables = read_nested_file(packed.data);
    bool names = true;
    for (auto& part : tables.parts) {
        if (!part.name.starts_with("game_resident_character_param") || part.data.size() != kBaseCharacters * kDefinitionRow) continue;
        const Bytes original = part.data;
        grow(part.data, kDefinitionRow);
        const auto define = [&](const AddedForm& added) {
            const size_t row = added.id * kDefinitionRow;
            change_row(added, "loadout", part.data, row, std::span(original).first(kBaseCharacters * kDefinitionRow), kDefinitionRow, loadout_fields(), added.donor);
            if (const PartSource* aura = part_of(added, &PartSources::aura)) {
                const uint32_t from = aura->base.value_or(added.donor);
                write_u32(part.data, row, aura->local ? added.id : aura->aura_type ? from : read_u32(original, from * kDefinitionRow));
            }
            const Form* const form = config_of(added);
            if (form && !form->presets.empty())
                for (size_t i = 0; i < 5; ++i) write_u32(part.data, row + 4 + i * 4, form->presets[0].skills[i]);
            if (form && form->power_battle) write_u32(part.data, row + 40, form->power_battle->standard);
        };
        for (const AddedForm& edited : edited_) define(edited);
        for (const AddedForm& added : forms_) {
            set_row(part.data, kDefinitionRow, added.id, original, added.donor);
            // Its five attacks must be some that the character has whose attacks it uses.
            std::copy_n(original.begin() + added.attacks * kDefinitionRow + 4, 20, part.data.begin() + added.id * kDefinitionRow + 4);
            define(added);
        }
        if (names) {
            part.data.resize(kNamesAt + forms_.size() * 2 * kNameSize);
            for (const AddedForm& added : forms_) {
                const size_t at = kNamesAt + (added.id - kFirst) * 2 * kNameSize;
                put_name(part.data, at, added.name);
                put_name(part.data, at + kNameSize, added.form_name);
            }
        }
        names = false;
    }
    if (names) throw std::runtime_error("the game's file has no table of characters");
    add_transformers(part_named(tables, "game_resident_transformer_info", kBaseCharacters * kTransformerRow).data);
    packed.data = pack(tables);
}

void AddedCharacters::extend_fight_file(PackedFile& file) {
    auto& packed = part_named(file, "operate_resident_param");
    PackedFile tables = read_nested_file(packed.data);
    std::vector<fs::path> folders;
    for (const auto* list : {&edited_, &forms_})
        for (const AddedForm& added : *list) std::ranges::copy(folders_of(added), std::back_inserter(folders));
    change_resident_tables(tables, folders, diagnostics_);
    Bytes& parameters = part_named(tables, "db_op_prm_resident_character_inf", kBaseCharacters * kParameterRow).data;
    const Bytes original = parameters;
    grow(parameters, kParameterRow);
    const auto define = [&](const AddedForm& added) {
        set_row(parameters, kParameterRow, added.id, original, base_of(added, {&PartSources::parameters}));
        const PartSource* const own = part_of(added, &PartSources::parameters);
        const AcceptedMod& mod = *added.form->mod;
        fs::path from = own && own->local ? *own->local : fs::path{};
        if (!mod.sources && mod.manifest.character.parameter_record) from = mod.folder / from_utf8(*mod.manifest.character.parameter_record);
        if (from.empty()) return;
        try {
            set_row(parameters, kParameterRow, added.id, read_row(from, original, kParameterRow, parameter_fields(), base_of(added, {&PartSources::parameters})), 0);
        } catch (const std::exception& error) {
            diagnostics_.push_back({"parameters_ignored", mod.manifest.id, error.what(), from});
        }
    };
    for (const AddedForm& edited : edited_) define(edited);
    for (const AddedForm& added : forms_) define(added);
    // How it follows up a hit: 8 rows for each profile, and the parameters say which profile. A form with its own gets a new one.
    constexpr size_t kPursuitTable = 22, kProfile = 128, kProfileAt = 141;
    Bytes& pursuits = tables.parts.at(kPursuitTable).data;
    const Bytes profiles = pursuits;
    for (const auto* list : {&edited_, &forms_})
        for (const AddedForm& added : *list) {
            uint8_t& profile = parameters[added.id * kParameterRow + kProfileAt];
            const size_t next = (pursuits.size() + kProfile - 1) / kProfile;
            Bytes own(kProfile);
            if (next > 255 || !change_row(added, "attack_pursuit", own, 0, profiles, kProfile, {}, profile)) continue;
            pursuits.resize(next * kProfile);
            pursuits.insert(pursuits.end(), own.begin(), own.end());
            profile = uint8_t(next);
        }
    read_move_lists(file);
    // The special skill of each character, taken by its number; the number of rows is in front.
    Bytes& specials = part_named(tables, "db_op_prm_resident_skill.", 4 + kBaseCharacters * kSpecialRow).data;
    Bytes rows(specials.begin() + 4, specials.end());
    const Bytes special = rows;
    grow(rows, kSpecialRow);
    for (const AddedForm& added : forms_) set_row(rows, kSpecialRow, added.id, special, added.donor);
    for (const auto* list : {&edited_, &forms_})
        for (const AddedForm& added : *list) change_row(added, "resident_skill", rows, added.id * kSpecialRow, special, kSpecialRow, {}, added.donor);
    specials.resize(4);
    specials.insert(specials.end(), rows.begin(), rows.end());
    Bytes& cancels = part_named(tables, "db_op_prm_resident_cancel_info", kGameCancelRows * kCancelRow).data;
    for (FormExtras& own : extras_) {
        if (own.cancels.empty()) continue;
        own.cancel_row = uint32_t(cancels.size() / kCancelRow);
        for (const uint16_t set : own.cancels) cancels.push_back(uint8_t(set >> 8)), cancels.push_back(uint8_t(set));
    }
    add_transformers(part_named(tables, "db_op_prm_resident_transformer_i", kBaseCharacters * kTransformerRow).data);
    packed.data = pack(tables);
}

// The Skill List of the pause menu has two numbers of texts for each of 14 attacks, by character.
void AddedCharacters::read_move_lists(const PackedFile& file) {
    constexpr size_t kHead = 16, kRow = 56;
    const auto part = [](const PackedFile& in, const char* name) {
        const auto found = std::ranges::find_if(in.parts, [&](const auto& one) { return one.name.starts_with(name); });
        return found == in.parts.end() ? Bytes{} : found->data;
    };
    const Bytes menu = part(file, "pause_menu_ALL_m");
    if (menu.empty()) return;
    const Bytes table = part(read_nested_file(part(read_nested_file(menu), "pause_menu_param")), "move_list_blast_exp_table");
    if (table.size() < kHead + kBaseCharacters * kRow) return;
    for (const auto* list : {&edited_, &forms_})
        for (const AddedForm& added : *list) {
            Bytes own(kRow);
            if (!change_row(added, "move_list", own, 0, std::span(table).subspan(kHead, kBaseCharacters * kRow), kRow, move_list_fields(), added.attacks)) continue;
            auto extras = std::ranges::find(extras_, added.id, &FormExtras::id);
            if (extras == extras_.end()) extras = extras_.insert(extras_.end(), FormExtras{added.id});
            for (size_t i = 0; i < extras->move_list.size(); ++i) extras->move_list[i] = read_u32(own, i * 4);
        }
}

AddedFile AddedCharacters::find(const std::string& path) const {
    const std::string wanted = lower(path);
    const auto begins = [&](const char* text) { return wanted.starts_with(text); };
    // Only names that begin with the number of a character: in "BTL_101_us.adx" it is something else.
    const size_t name_at = wanted.rfind('\\') + 1;
    size_t at = 0;
    for (const std::string start : {"chara_up_chips_l_", "chara_up_chips_r_", "chara_", "character_face_", "effect_aura_type_", "se_chara_us_", "se_chara_jp_", "cv_", "versus_chara_"})
        if (!at && wanted.compare(name_at, start.size(), start) == 0) at = name_at + start.size();
    if (!at || wanted.size() < at + 3) return {};
    const auto added = std::ranges::find(forms_, wanted.substr(at, 3), [](const AddedForm& form) { return std::to_string(form.id); });
    if (added == forms_.end()) return {};
    const auto game_file = [&](uint32_t number, size_t digits = 3) {
        std::string result = path;
        const std::string text = three_digits(number);
        return AddedFile{{}, result.replace(at, 3, digits == 2 && number < 100 ? text.substr(1) : text)};
    };

    // "_m" is the "s" of the archive names, and for a model or portrait also in mods.
    const std::string stem = wanted.substr(0, wanted.rfind('.'));
    const char last = stem.back();
    const Component component = last == 'i' ? Component::I : last == 'v' ? Component::V : Component::S;
    const auto number_after = [&](size_t from) { return uint32_t(std::strtoul(wanted.c_str() + from, nullptr, 10)); };
    const Form* const config = config_of(*added);
    const uint32_t form = config ? config->id : added->form->number;
    const auto local = [&](const std::function<bool(const AssetName&)>& same) -> fs::path {
        for (const LocalArchive& archive : added->form->mod->archives.archives)
            if (archive.form == form && same(archive.name)) return archive.path;
        return {};
    };
    const auto choose = [&](const fs::path& own, std::initializer_list<Part> parts) { return own.empty() ? game_file(base_of(*added, parts)) : AddedFile{own, {}}; };
    // A file in a folder that the mod names, which has the name of the game's file with the mod's number, or the last letter "s" for "m".
    const auto in_folder = [&](Part part) -> fs::path {
        const PartSource* const source = part_of(*added, part);
        if (!source || !source->local || !is_folder(*source->local)) return {};
        std::string name = stem.substr(stem.rfind('\\') + 1);
        name.replace(at - (stem.rfind('\\') + 1), 3, three_digits(added->form->number));
        std::string other = name;
        if (other.back() == 'm') other.back() = 's';
        std::error_code error;
        for (const auto& entry : fs::directory_iterator(*source->local, error)) {
            const std::string file = utf8(entry.path().filename()), plain = game_name(file.substr(0, file.rfind('.')));
            if (is_packed_name(file) && (plain == name || plain == other) && is_own_file(entry.path(), added->form->mod->folder)) return entry.path();
        }
        return {};
    };

    if (last == 'v')
        for (const OwnPicture& own : pictures_)
            if (own.id == added->id && !own.pixels.empty() && wanted.compare(name_at, at - name_at, own.prefix) == 0) return {own.pixels, {}};

    if (begins("battle\\character\\model\\")) {
        const bool damaged = wanted.compare(at + 3, 3, "_d_") == 0;
        const uint32_t costume = number_after(at + (damaged ? 6 : 4));
        fs::path own;
        // A mod need not have every costume of the character it starts from, nor damaged ones.
        for (const auto& [number, broken] : {std::pair{costume, damaged}, {costume, false}, {1u, damaged}, {1u, false}})
            if (own.empty()) own = local([&](const AssetName& n) { return n.kind == AssetKind::Model && n.costume == number && n.damaged == broken && n.component == component; });
        return choose(own, {&PartSources::model});
    }
    if (begins("battle\\character\\common\\")) {
        const AssetKind kind = last == 'v' ? AssetKind::Effect : AssetKind::Operation;
        return choose(local([&](const AssetName& n) { return n.kind == kind; }), {&PartSources::moveset});
    }
    if (begins("battle\\character\\blast\\")) {
        const uint32_t attack = number_after(stem.rfind('_', stem.size() - 3) + 1);
        const AssetKind kind = component == Component::S ? AssetKind::BlastOperation : AssetKind::BlastEffect;
        const auto own = local([&](const AssetName& n) { return n.kind == kind && n.attack == attack && (kind == AssetKind::BlastOperation || n.component == component); });
        return choose(own, {&PartSources::attacks, &PartSources::moveset});
    }
    if (begins("battle\\character\\screen\\")) {
        fs::path own = local([&](const AssetName& n) { return n.kind == AssetKind::Face && n.component == component; });
        if (own.empty()) own = in_folder(&PartSources::hud);
        return choose(own, {&PartSources::hud, &PartSources::character_select, &PartSources::model});
    }
    if (begins("battle\\character\\sound\\")) {
        const std::string language = wanted.substr(wanted.find("se_chara_") + 9, 2);
        fs::path own = local([&](const AssetName& n) { return n.kind == AssetKind::Reaction && n.language == language; });
        if (own.empty()) own = local([&](const AssetName& n) { return n.kind == AssetKind::Reaction; });
        return choose(own, {&PartSources::reaction, &PartSources::voice});
    }
    if (begins("battle\\effect\\aura\\")) {
        const auto own = local([&](const AssetName& n) { return n.kind == AssetKind::Aura && (n.component == Component::V) == (last == 'v'); });
        return own.empty() ? game_file(0, 2) : AddedFile{own, {}};
    }
    if (begins("sound\\")) return game_file(base_of(*added, {&PartSources::voice}));  // for a mod's own voices see find_voice()
    return choose(in_folder(&PartSources::character_select), {&PartSources::character_select, &PartSources::model});
}

fs::path AddedCharacters::find_voice(const std::string& path, const std::string& name) const {
    const std::string wanted = lower(path);
    const size_t at = wanted.rfind("\\cv_");
    if (at == std::string::npos || wanted.size() < at + 7) return {};
    const auto added = std::ranges::find(forms_, wanted.substr(at + 4, 3), [](const AddedForm& form) { return std::to_string(form.id); });
    if (added == forms_.end()) return {};
    const std::string plain = game_name(name.substr(0, name.rfind('.')));
    const Form* const config = config_of(*added);
    const uint32_t number = config ? config->id : added->form->number;
    for (const LocalVoice& voice : added->form->mod->archives.voices)
        if (voice.form == number && voice.name == plain) return voice.path;
    return {};
}

}  // namespace rb2::modloader
