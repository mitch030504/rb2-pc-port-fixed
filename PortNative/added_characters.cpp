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
#include "picture.h"
#include "ps3_convert.h"
#include "third_party/nlohmann/json.hpp"
#include "zip.h"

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
        if (own.size() > kSeats) {
            diagnostics_.push_back({"added_character_skipped", mod->manifest.id, "the game has room for 27 forms of a character", mod->folder});
            continue;
        }
        if (id < kBaseCharacters && std::ranges::none_of(registry.forms, [&](const RegisteredForm& form) { return form.mod == mod; })) {
            bare_.push_back({id, 0, id, mod});  // it has no list of forms
            edited_.push_back({id, id, id, id, {}, {}, &bare_.back()});
        }
        if (own.empty()) continue;
        const size_t first = forms_.size();
        for (const RegisteredForm* form : own) {
            AddedForm added{forms_.size() < kSeats ? uint32_t(kFirst + forms_.size()) : kNobody, 0, 0, 0, mod->config ? mod->config->name : mod->manifest.name, {}, form};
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
    read_names();
    rows_.resize(forms_.size()), last_used_.resize(forms_.size());
    number_again();
}

const AddedForm* AddedCharacters::form(uint32_t id) const {
    const auto found = id < kFirst ? forms_.end() : std::ranges::find(forms_, id, &AddedForm::id);
    return found == forms_.end() ? nullptr : &*found;
}

bool AddedCharacters::seat(std::span<const AddedForm* const> wanted) {
    std::vector<size_t> needed;
    for (const AddedForm* const form : wanted) need(needed, form->form->number);
    return give_numbers(needed);
}

bool AddedCharacters::seat_fight(std::span<const AddedForm* const> wanted, std::span<const uint32_t> base) {
    std::vector<size_t> needed;
    for (const AddedForm* const form : wanted) need(needed, form->form->number);
    const auto need_next = [&](const AddedForm& form) {
        if (!form.form->transformer) return;
        for (const TransformBranch& branch : form.form->transformer->branches) need(needed, branch.destination_id);
        if (form.form->transformer->fusion)
            for (const FusionBranch& branch : form.form->transformer->fusion->branches) need(needed, branch.destination_id);
    };
    for (const uint32_t character : base)
        for (const AddedForm& edited : edited_)
            if (character < families_.size() && families_[edited.id] == families_[character]) need_next(edited);
    for (size_t n = 0; n < needed.size(); ++n) {
        const AddedForm& form = forms_[needed[n]];
        for (const AddedForm& other : forms_)
            if (other.form->mod == form.form->mod && other.form->character == form.form->character) need(needed, other.form->number);
        need_next(form);
    }
    return give_numbers(needed);
}

void AddedCharacters::need(std::vector<size_t>& needed, uint32_t in_mod) const {
    const auto form = std::ranges::find_if(forms_, [&](const AddedForm& one) { return one.form->number == in_mod; });
    const size_t i = size_t(form - forms_.begin());
    if (form != forms_.end() && needed.size() < kSeats && !std::ranges::contains(needed, i)) needed.push_back(i);
}

bool AddedCharacters::give_numbers(const std::vector<size_t>& needed) {
    ++uses_;
    for (const size_t i : needed) last_used_[i] = uses_;
    bool changed = false;
    for (const size_t i : needed) {
        if (forms_[i].id != kNobody) continue;
        changed = true;
        if (std::ranges::count(forms_, kNobody, &AddedForm::id) == ptrdiff_t(forms_.size() - kSeats)) {  // all are taken
            size_t oldest = i;
            for (size_t other = 0; other < forms_.size(); ++other)
                if (forms_[other].id != kNobody && (oldest == i || last_used_[other] < last_used_[oldest])) oldest = other;
            forms_[oldest].id = kNobody;
        }
        // Not the number that was free last: the game may still show its picture.
        while (form(next_number_)) next_number_ = next_number_ == kLast ? kFirst : next_number_ + 1;
        forms_[i].id = next_number_;
        next_number_ = next_number_ == kLast ? kFirst : next_number_ + 1;
    }
    if (changed) number_again();
    return changed;
}

// What other forms are called in the game, after their numbers changed.
void AddedCharacters::number_again() {
    for (FormExtras& own : extras_) {
        for (auto* const lines : {&own.intro, &own.victory})
            for (FormExtras::Line& line : *lines) line.opponent = number_in_game(line.of);
        for (FormExtras::Quiet& quiet : own.quiet) quiet.destination = number_in_game(quiet.of);
    }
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
    const auto found = id == kNobody ? extras_.end() : std::ranges::find_if(extras_, [&](const FormExtras& own) { return own.form->id == id; });
    return found == extras_.end() ? nullptr : &*found;
}
const FormExtras* AddedCharacters::extras(const AddedForm& form) const {
    const auto found = std::ranges::find(extras_, &form, &FormExtras::form);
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

// The numbers that a form's pictures and names can have: its own, and the "presentation_id" of character.json.
static std::vector<uint32_t> numbers_of(const AddedForm& added) {
    std::vector<uint32_t> numbers{added.form->number};
    if (const Form* const config = config_of(added); config && config->presentation_id) numbers.push_back(*config->presentation_id);
    return numbers;
}

fs::path AddedCharacters::picture_file(const AddedForm& added, const std::string& name) const {
    const fs::path& root = added.form->mod->folder;
    const std::vector<uint32_t> numbers = numbers_of(added);
    // The files' names are those of the game's pictures; "__tx2d_5" behind one is its number in the game's file, for names that are there several times.
    const auto find = [](const std::map<std::string, fs::path>& pictures, const std::string& wanted) {
        auto at = pictures.find(wanted);
        if (at == pictures.end()) at = pictures.lower_bound(wanted + "__tx2d_");
        return at != pictures.end() && (at->first == wanted || at->first.starts_with(wanted + "__tx2d_")) ? at->second : fs::path();
    };
    const PartSource* const own = part_of(added, &PartSources::character_select);
    const auto alone = own && own->local ? pictures_in(*own->local, root) : std::map<std::string, fs::path>{};
    for (const uint32_t number : numbers)
        if (fs::path file = find(alone, name + three_digits(number)); !file.empty()) return file;
    // In the folder of "character_select": "local:..." the pictures can also have any other number, such as that of the game's character.
    for (const auto& [file, path] : alone) {
        const std::string plain = file.substr(0, file.find("__tx2d_"));
        if (plain.size() == name.size() + 3 && plain.starts_with(name) && plain.find_first_not_of("0123456789", name.size()) == std::string::npos) return path;
    }
    for (const fs::path& folder : folders_of(added)) {
        const auto pictures = pictures_in(folder / "CharacterSelect", root);
        for (const uint32_t number : numbers)
            if (fs::path file = find(pictures, name + three_digits(number)); !file.empty()) return file;
    }
    return {};
}

// CharacterSelect/<name of the game's picture>.png or .jpg with the mod's number: "chara_up_chips_l_304.png".
void AddedCharacters::read_pictures(const AddedForm& added) {
    struct Kind {
        const char *file, *picture;  // what the names begin with, of the game's file and of the picture in it
        uint32_t width, height;
    };
    constexpr Kind kinds[] = {{"chara_up_chips_l_", "chara_up_chips_l_", 1024, 1024}, {"chara_up_chips_r_", "chara_up_chips_r_", 1024, 1024},
                              {"versus_chara_", "versus_chara_", 128, 512}, {"character_face_", "character_face_", 128, 128}, {"character_face_", "sc_chara_", 128, 128}};
    for (const Kind& kind : kinds) {
        if (std::ranges::any_of(pictures_, [&](const OwnPicture& own) { return own.form == &added && own.prefix == kind.file; })) continue;
        if (const fs::path file = picture_file(added, kind.picture); !file.empty()) pictures_.push_back({&added, kind.file, kind.width, kind.height, file, {}});
    }
}

void AddedCharacters::convert_pictures(const fs::path& cache) {
    std::error_code error;
    for (OwnPicture& own : pictures_) try {
            const std::string place = utf8(own.picture);
            const std::string name = own.prefix + std::to_string(own.form->form->number) + '_' + std::to_string(zip::crc32(place));
            const fs::path path = cache / (name + "_v.pak");
            // Made the last time the game ran.
            if (fs::last_write_time(path, error) > fs::last_write_time(own.picture) && !error) {
                own.pixels = path;
                continue;
            }
            const Bytes rows = read_picture(own.picture, own.width, own.height);
            Bytes tiled(rows.size());
            for (uint32_t y = 0; y < own.height; ++y)
                for (uint32_t x = 0; x < own.width; ++x) std::copy_n(rows.begin() + (size_t(y) * own.width + x) * 4, 4, tiled.begin() + tiled_offset(x, y, own.width, 2));
            PackedFile file{1, 4096, {{{}, name + ".vram", std::move(tiled)}}};
            const Bytes bytes = pack(file);
            fs::create_directories(cache);
            ModFileWriter out(path, ModFile(own.picture).encrypted(), bytes.size());
            if (!out.write(bytes.data(), bytes.size()) || !out.close()) throw std::runtime_error("cannot write " + utf8(path));
            own.pixels = path;
        } catch (const std::exception& e) {
            diagnostics_.push_back({"picture_ignored", utf8(own.picture.filename()), e.what(), own.picture});
        }
    // Those of mods that are gone.
    std::vector<fs::path> old;
    for (const auto& entry : fs::directory_iterator(cache, error))
        if (utf8(entry.path().filename()).ends_with("_v.pak") && std::ranges::find(pictures_, entry.path(), &OwnPicture::pixels) == pictures_.end()) old.push_back(entry.path());
    for (const fs::path& file : old) fs::remove(file, error);
}

void AddedCharacters::read_extras(const AddedForm& added) {
    using nlohmann::json;
    const AcceptedMod& mod = *added.form->mod;
    const std::vector<fs::path> folders = folders_of(added);

    FormExtras extras{&added};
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
                const uint32_t opponent = uint32_t(whole(line.at(0), 0, UINT32_MAX));
                const FormExtras::Line read{kNobody, uint32_t(whole(line.at(1), 0, UINT8_MAX)), line.size() > 2 ? uint32_t(whole(line[2], 1, 2)) : 1, opponent};
                if (opponent < kBaseCharacters || std::ranges::any_of(forms_, [&](const AddedForm& form) { return form.form->number == opponent; })) lines.push_back(read);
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
    // Written by the original's editor, for one form or for all.
    for (const char* const name : {"studio_resources.json", "Forms/Common/studio_resources.json"})
        if (!extras.rush_source) read(name, [&](const json& root, FormExtras& to) { if (root.contains("attack_source")) to.rush_source = uint32_t(whole(root["attack_source"], 0, kBaseCharacters - 1)); });
    read("transformation.json", [&](const json& root, FormExtras& to) { to.whole_loop = root.value("whole_loop", false); });
    if (added.form->transformer)
        for (const TransformBranch& branch : added.form->transformer->branches) {
            const auto off = [](const std::optional<bool>& own) { return !own.value_or(true); };
            const FormExtras::Quiet quiet{kNobody, off(branch.start_voice), off(branch.arrival_voice), off(branch.start_face), off(branch.arrival_face), branch.destination_id};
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

// A line of text from a mod's file; empty if there is none or it is not usable.
std::string AddedCharacters::read_text(const fs::path& file, const AcceptedMod& mod) {
    if (!is_own_file(file, mod.folder)) return {};
    std::istringstream stream = open_mod_file(file);
    std::string text(256, 0);
    text.resize(size_t(stream.read(text.data(), std::streamsize(text.size())).gcount()));
    if (text.starts_with("\xEF\xBB\xBF")) text.erase(0, 3);
    text = text.substr(0, text.find_first_of(std::string_view("\r\n\0", 3)));
    if (!text.empty() && is_utf8(text)) return text;
    if (std::ranges::find(diagnostics_, file, &Diagnostic::path) == diagnostics_.end()) diagnostics_.push_back({"name_ignored", mod.manifest.id, "it must be a line of UTF-8 text", file});
    return {};
}

// CharacterSelect/Names/CharacterName_<number>_US.txt or FormName_<number>_US.txt
std::string AddedCharacters::own_name(const AddedForm& added, const char* kind, std::span<const uint32_t> numbers) {
    std::vector<fs::path> folders;
    if (const PartSource* own = part_of(added, &PartSources::character_select); own && own->local) folders.push_back(*own->local);
    for (const fs::path& folder : folders_of(added)) folders.push_back(folder / "CharacterSelect");
    for (const uint32_t number : numbers)
        for (const fs::path& folder : folders)
            if (std::string text = read_text(folder / "Names" / (kind + three_digits(number) + "_US.txt"), *added.form->mod); !text.empty()) return text;
    return {};
}

void AddedCharacters::read_names() {
    for (AddedForm& form : forms_) {
        if (std::string own = own_name(form, "CharacterName_", {{form.form->character}}); !own.empty()) form.name = std::move(own);
        if (std::string own = own_name(form, "FormName_", numbers_of(form)); !own.empty()) form.form_name = std::move(own);
    }
    for (const AddedForm& form : edited_) {
        const AcceptedMod& mod = *form.form->mod;
        std::string name = own_name(form, "CharacterName_", {{form.form->character}}), form_name = own_name(form, "FormName_", numbers_of(form));
        if (name.empty()) name = mod.config ? mod.config->name : mod.manifest.character.name;
        if (const Form* const config = config_of(form); config && form_name.empty() && form.id != form.form->character) form_name = config->name;
        if (!name.empty()) new_names_.push_back({form.id, false, std::move(name)});
        if (!form_name.empty()) new_names_.push_back({form.id, true, std::move(form_name)});
    }
}

void AddedCharacters::extend_names(PackedFile& file) {
    Bytes& data = part_named(file, "K_CharacterName_").data;
    PackedFile texts = read_nested_file(data);
    if (texts.parts.size() != kGameNames) throw std::runtime_error("the game's file has another number of names");
    for (const NewName& own : new_names_) {
        Bytes text(kNameSize);
        put_name(text, 0, own.name, text.size());
        texts.parts.push_back({{}, "CharacterName_" + std::to_string(texts.parts.size()), std::move(text)});
    }
    data = pack(texts);
}

// A row has the numbers of the name at 4 and of the form's name at 8, the number of forms at 12 and from 16 on their characters. All forms have the name of the first one.
void AddedCharacters::extend_character_list(PackedFile& file) {
    constexpr size_t kRow = 80, kForms = 16;
    Bytes& rows = part_named(file, "cs_main.dat", kBaseCharacters * kRow).data;
    for (const bool alone : {false, true})
        for (size_t i = 0; i < new_names_.size(); ++i) {
            const NewName& own = new_names_[i];
            const size_t row = own.character * kRow;
            const uint32_t text = uint32_t(kGameNames + i);
            if (own.of_form || alone) write_u32(rows, row + (own.of_form ? 8 : 4), text);
            else if (read_u32(rows, row + 16) == own.character)
                for (size_t form = 0; form < std::min<size_t>(read_u32(rows, row + 12), kForms); ++form)
                    if (const uint32_t other = read_u32(rows, row + 16 + form * 4); other < kBaseCharacters) write_u32(rows, other * kRow + 4, text);
        }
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
            if (std::sscanf(file.c_str(), "skill_%5u_us.txt%n", &number, &end) != 1 || size_t(end) != file.size()) continue;
            const bool whole = number >= 100;
            if (whole && number / 100 != added.form->number) continue;
            if (std::string text = read_text(entry.path(), mod); !text.empty()) found[whole][number % 100] = std::move(text);
        }
        for (auto* const list : {&found[1], &found[0]}) names.merge(*list);
    }
    for (auto& [attack, name] : names) attack_names_.push_back({&added, attack, std::move(name)});
}

uint32_t AddedCharacters::attack_name(uint32_t id, uint32_t attack) const {
    for (size_t i = 0; i < attack_names_.size(); ++i)
        if (attack_names_[i].form->id == id && id != kNobody && attack_names_[i].attack == attack) return uint32_t(kGameAttackNames + i);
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
        if (other.form->character == added.form->character && other.id != kNobody) family.push_back(&other);
    const auto number = [&](uint32_t in_mod) { return number_in_game(in_mod); };

    Bytes row(kTransformerRow, 0);
    row[0] = uint8_t(family.empty() ? added.id : family.front()->id);
    row[1] = 0;  // effect
    row[2] = kNobody;
    std::fill_n(row.begin() + 3, 4, kNobody);   // turns into; behind it for each of these the ki it costs, the animation and the state
    std::fill_n(row.begin() + 15, 4, 8);        // state: 0 to 2 for a next form, 7 for back to the first, 8 for none
    row[19] = 67, row[20] = kNobody;            // whom it fuses with, and whom that looks like; 67 and 100 stand for nobody
    std::fill_n(row.begin() + 21, 4, kNobody);  // fuses into, with costs and animations behind it
    const Transformer* const transformer = added.form->transformer;
    if (!transformer) {  // back to the first form, and on to the next ones
        size_t slot = 0;
        if (!family.empty() && &added != family.front() && added.id != family.front()->id) row[3] = uint8_t(family.front()->id), row[15] = 7, slot = 1;
        uint8_t state = 0;
        for (const AddedForm* other : family)
            if (other > &added && slot < 4) row[3 + slot] = uint8_t(other->id), row[7 + slot] = uint8_t(30 + 10 * state), row[15 + slot] = std::min<uint8_t>(state++, 2), ++slot;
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

void AddedCharacters::write_transformers(uint8_t* table) const {
    for (const auto* list : {&forms_, &edited_})
        for (const AddedForm& form : *list)
            if (form.id != kNobody && (list == &forms_ || form.form->transformer)) {
                Bytes row = transformer_row(form);
                // Some movements show a second body on the way, as Frieza's do, and the game stops without one. Where the mod names none, it is that of
                // the base game's movements: the next form there is the next form here.
                const PartSource* const moves = part_of(form, &PartSources::moveset);
                const uint8_t* const base = table + (moves ? moves->base.value_or(form.donor) : form.donor) * kTransformerRow;
                if (row[2] == kNobody && base[2] != kNobody) row[2] = base[2] == base[3] ? row[3] : base[2];
                std::ranges::copy(row, table + form.id * kTransformerRow);
            }
    // The game compares the partner of a fusion with the first number in the row of who is in the team, which is the first form's.
    for (const auto* list : {&forms_, &edited_})
        for (const AddedForm& form : *list) {
            if (form.id == kNobody) continue;
            uint8_t& partner = table[form.id * kTransformerRow + 19];
            partner = partner == kNobody ? 67 : table[partner * kTransformerRow];
        }
}

bool AddedCharacters::write_tables(uint8_t* tables, const Bytes& head, bool menus) const {
    if (head.empty() || !std::equal(head.begin(), head.end(), tables)) return false;
    constexpr size_t kList = 16, kEntry = 48, kName = 16;  // see pack()
    // The table with this name and room for all numbers.
    const auto table = [&](const char* name, size_t least, size_t skip = 0) -> uint8_t* {
        for (size_t at = kList; at < head.size(); at += kEntry)
            if (std::string_view(reinterpret_cast<const char*>(&head[at + kName]), kEntry - kName).starts_with(name) && read_u32(head, at + 4) >= least && !skip--) return tables + read_u32(head, at);
        return nullptr;
    };
    for (size_t i = 0; i < forms_.size(); ++i) {
        const AddedForm& form = forms_[i];
        if (form.id == kNobody) continue;
        if (!menus) {
            std::ranges::copy(rows_[i].parameters, table("db_op_prm_resident_character_inf", 0) + form.id * kParameterRow);
            std::ranges::copy(rows_[i].special, table("db_op_prm_resident_skill.", 0) + 4 + form.id * kSpecialRow);
            continue;
        }
        for (size_t t = 0; t < rows_[i].definitions.size(); ++t) {
            uint8_t* const definitions = table("game_resident_character_param", (kLast + 1) * kDefinitionRow, t);
            Bytes row = rows_[i].definitions[t];
            if (rows_[i].own_aura) write_u32(row, 0, form.id);
            std::ranges::copy(row, definitions + form.id * kDefinitionRow);
            if (t) continue;
            Bytes names(2 * kNameSize);
            put_name(names, 0, form.name), put_name(names, kNameSize, form.form_name);
            std::ranges::copy(names, definitions + kNamesAt + (form.id - kFirst) * names.size());
        }
    }
    write_transformers(table(menus ? "game_resident_transformer_info" : "db_op_prm_resident_transformer_i", (kLast + 1) * kTransformerRow));
    return true;
}

void AddedCharacters::extend_menu_file(PackedFile& file) {
    auto& packed = part_named(file, "game_resident_param_m");
    PackedFile tables = read_nested_file(packed.data);
    bool names = true;
    for (Rows& rows : rows_) rows.definitions.clear();
    for (auto& part : tables.parts) {
        if (!part.name.starts_with("game_resident_character_param") || part.data.size() != kBaseCharacters * kDefinitionRow) continue;
        const Bytes original = part.data;
        grow(part.data, kDefinitionRow);
        const auto define = [&](const AddedForm& added, Bytes& to, size_t row) {
            change_row(added, "loadout", to, row, std::span(original).first(kBaseCharacters * kDefinitionRow), kDefinitionRow, loadout_fields(), added.donor);
            if (const PartSource* aura = part_of(added, &PartSources::aura)) {
                const uint32_t from = aura->base.value_or(added.donor);
                write_u32(to, row, aura->local ? added.id : aura->aura_type ? from : read_u32(original, from * kDefinitionRow));
            }
            const Form* const form = config_of(added);
            if (form && !form->presets.empty())
                for (size_t i = 0; i < 5; ++i) write_u32(to, row + 4 + i * 4, form->presets[0].skills[i]);
            if (form && form->power_battle) write_u32(to, row + 40, form->power_battle->standard);
        };
        for (const AddedForm& edited : edited_) define(edited, part.data, edited.id * kDefinitionRow);
        for (size_t i = 0; i < forms_.size(); ++i) {
            const AddedForm& added = forms_[i];
            const auto game = original.begin() + ptrdiff_t(added.donor * kDefinitionRow);
            Bytes row(game, game + ptrdiff_t(kDefinitionRow));
            // Its five attacks must be some that the character has whose attacks it uses.
            std::copy_n(original.begin() + ptrdiff_t(added.attacks * kDefinitionRow + 4), 20, row.begin() + 4);
            define(added, row, 0);
            const PartSource* const aura = part_of(added, &PartSources::aura);
            rows_[i].own_aura = aura && aura->local;
            rows_[i].definitions.push_back(std::move(row));
        }
        if (names) part.data.resize(kNamesAt + std::min<size_t>(forms_.size(), kSeats) * 2 * kNameSize);
        names = false;
    }
    if (names) throw std::runtime_error("the game's file has no table of characters");
    grow(part_named(tables, "game_resident_transformer_info", kBaseCharacters * kTransformerRow).data, kTransformerRow);
    packed.data = pack(tables);
    menu_head_.assign(packed.data.begin(), packed.data.begin() + ptrdiff_t(16 + tables.parts.size() * 48));
    write_menu_tables(packed.data.data());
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
    const auto define = [&](const AddedForm& added, Bytes& to, uint32_t row) {
        set_row(to, kParameterRow, row, original, base_of(added, {&PartSources::parameters}));
        const PartSource* const own = part_of(added, &PartSources::parameters);
        const AcceptedMod& mod = *added.form->mod;
        fs::path from = own && own->local ? *own->local : fs::path{};
        if (!mod.sources && mod.manifest.character.parameter_record) from = mod.folder / from_utf8(*mod.manifest.character.parameter_record);
        if (from.empty()) return;
        try {
            set_row(to, kParameterRow, row, read_row(from, original, kParameterRow, parameter_fields(), base_of(added, {&PartSources::parameters})), 0);
        } catch (const std::exception& error) {
            diagnostics_.push_back({"parameters_ignored", mod.manifest.id, error.what(), from});
        }
    };
    for (const AddedForm& edited : edited_) define(edited, parameters, edited.id);
    for (size_t i = 0; i < forms_.size(); ++i) rows_[i].parameters.resize(kParameterRow), define(forms_[i], rows_[i].parameters, 0);
    // How it follows up a hit: 8 rows for each profile, and the parameters say which profile. A form with its own gets a new one.
    constexpr size_t kPursuitTable = 22, kProfile = 128, kProfileAt = 141;
    Bytes& pursuits = tables.parts.at(kPursuitTable).data;
    const Bytes profiles = pursuits;
    for (const auto* list : {&edited_, &forms_})
        for (const AddedForm& added : *list) {
            uint8_t& profile = list == &forms_ ? rows_[size_t(&added - forms_.data())].parameters[kProfileAt] : parameters[added.id * kParameterRow + kProfileAt];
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
    for (const AddedForm& edited : edited_) change_row(edited, "resident_skill", rows, edited.id * kSpecialRow, special, kSpecialRow, {}, edited.donor);
    for (size_t i = 0; i < forms_.size(); ++i) {
        const AddedForm& added = forms_[i];
        rows_[i].special.resize(kSpecialRow);
        set_row(rows_[i].special, kSpecialRow, 0, special, added.donor);
        change_row(added, "resident_skill", rows_[i].special, 0, special, kSpecialRow, {}, added.donor);
    }
    specials.resize(4);
    specials.insert(specials.end(), rows.begin(), rows.end());
    Bytes& cancels = part_named(tables, "db_op_prm_resident_cancel_info", kGameCancelRows * kCancelRow).data;
    for (FormExtras& own : extras_) {
        if (own.cancels.empty() || cancels.size() / kCancelRow > UINT8_MAX) continue;  // the moveset has a byte for it
        own.cancel_row = uint32_t(cancels.size() / kCancelRow);
        for (const uint16_t set : own.cancels) cancels.push_back(uint8_t(set >> 8)), cancels.push_back(uint8_t(set));
    }
    Bytes& transformers = part_named(tables, "db_op_prm_resident_transformer_i", kBaseCharacters * kTransformerRow).data;
    for (size_t i = 0; i < families_.size(); ++i) families_[i] = transformers[i * kTransformerRow];
    grow(transformers, kTransformerRow);
    packed.data = pack(tables);
    fight_head_.assign(packed.data.begin(), packed.data.begin() + ptrdiff_t(16 + tables.parts.size() * 48));
    write_fight_tables(packed.data.data());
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
            auto extras = std::ranges::find(extras_, &added, &FormExtras::form);
            if (extras == extras_.end()) extras = extras_.insert(extras_.end(), FormExtras{&added});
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
    const AddedForm* const added = form(uint32_t(std::strtoul(wanted.substr(at, 3).c_str(), nullptr, 10)));
    if (!added) return {};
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
    const uint32_t in_mod = config ? config->id : added->form->number;
    const auto local = [&](const std::function<bool(const AssetName&)>& same) -> fs::path {
        for (const LocalArchive& archive : added->form->mod->archives.archives)
            if (archive.form == in_mod && same(archive.name)) return archive.path;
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
            if (own.form == added && !own.pixels.empty() && wanted.compare(name_at, at - name_at, own.prefix) == 0) return {own.pixels, {}};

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
    const AddedForm* const added = form(uint32_t(std::strtoul(wanted.substr(at + 4, 3).c_str(), nullptr, 10)));
    if (!added) return {};
    const std::string plain = game_name(name.substr(0, name.rfind('.')));
    const Form* const config = config_of(*added);
    const uint32_t number = config ? config->id : added->form->number;
    for (const LocalVoice& voice : added->form->mod->archives.voices)
        if (voice.form == number && voice.name == plain) return voice.path;
    return {};
}

}  // namespace rb2::modloader
