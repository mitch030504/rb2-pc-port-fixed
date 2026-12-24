#include "custom_sets.h"

#include <algorithm>
#include <bit>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <rex/kernel/heap.h>
#include <rex/kernel/thread_state.h>
#include <rex/logging/log_category.h>

#include "character_select.h"
#include "mods.h"

namespace {

using Sets = std::array<CustomSet, 3>;
using Words = std::array<uint32_t, sizeof(Sets) / 4>;
constexpr uint32_t kNone = 0xFFFFFFFF, kAttacks = 28;

const rb2::modloader::AddedForm* added_form(uint32_t id) {
    if (!GetAddedCharacters()) return nullptr;
    const auto& forms = GetAddedCharacters()->forms();
    const auto form = std::ranges::find(forms, id, &rb2::modloader::AddedForm::id);
    return form == forms.end() ? nullptr : &*form;
}
// Its number in the game changes with the other mods.
std::string name_of(const rb2::modloader::AddedForm& form) { return std::to_string(form.form->number) + ' ' + form.form->mod->manifest.id; }

// Lines with the 51 numbers of a form's sets, its own number and the name of its mod.
std::map<std::string, Sets>& all_sets() {
    static std::map<std::string, Sets> sets = [] {
        std::map<std::string, Sets> found;
        std::ifstream file(GetUltimateFile("sets.txt"));
        for (std::string line; std::getline(file, line);) {
            std::istringstream text(line);
            Words words;
            for (uint32_t& word : words) {
                int64_t number = -1;
                text >> number, word = uint32_t(number);
            }
            std::string name;
            // The game reads files by these numbers. shortcut: a mod that later loses an attack from 14 up needs the set to be made again.
            Sets sets = std::bit_cast<Sets>(words);
            for (CustomSet& set : sets)
                for (uint32_t& skill : set.skills) skill = skill < kAttacks ? skill : 0;
            if (text >> std::ws && std::getline(text, name)) found[name] = sets;
        }
        return found;
    }();
    return sets;
}

void save_sets() {
    const std::filesystem::path file = GetUltimateFile("sets.txt"), fresh = GetUltimateFile("sets.txt.new");
    std::error_code error;
    std::filesystem::create_directories(file.parent_path(), error);
    std::ofstream out(fresh);
    for (const auto& [name, sets] : all_sets()) {
        for (const uint32_t word : std::bit_cast<Words>(sets)) out << int32_t(word) << ' ';
        out << name << '\n';
    }
    out.close();
    if (out) std::filesystem::rename(fresh, file, error);
    if (!out || error) REXLOG_WARN("the sets of added characters cannot be saved");
}

// Before the player makes any: those of the mod, or no items and the attacks that the character has.
Sets first_sets(const Memory& memory, uint32_t form, uint32_t row) {
    Sets sets;
    const auto* const extras = GetAddedCharacters()->extras(form);
    for (uint32_t i = 0; i < sets.size(); ++i) {
        CustomSet& set = sets[i];
        set.items.fill(kNone), set.power.fill(memory.get(row + 40));
        for (uint32_t skill = 0; skill < 5; ++skill) set.skills[skill] = memory.get(row + 4 + skill * 4);
        if (!extras || extras->presets.size() <= i + 1) continue;
        const auto& preset = extras->presets[i + 1];
        set.skills = preset.skills;
        size_t place = 0;
        for (uint32_t item = 0; item < 384 && place < set.items.size(); ++item)
            if (preset.items[item / 32] >> item % 32 & 1) set.items[place++] = item;
    }
    return sets;
}

// The menu Ultimate Customize, once per frame: (menu). An added character stands there in the place of the one it starts from, whose words are
// the added one's only for as long as the menu runs. So nobody else sees them, and what the game writes into the save file is never touched.
// Its page of attacks works with the character whose attacks the added one has.
Hook set_list{0x8236BEE8, nullptr};
uint32_t editing = 0;
extern Hook customize_tick, attack_page;
void AttackPage(PPCContext& __restrict ctx, uint8_t* base) {  // (page, character)
    if (const auto* const form = editing ? added_form(editing) : nullptr) ctx.r4.u64 = form->attacks;
    attack_page.game(ctx, base);
}
Hook attack_page{0x82314F40, AttackPage};
void CustomizeTick(PPCContext& __restrict ctx, uint8_t* base) {
    constexpr uint32_t kState = 56, kItemPage = 76, kAttackPage = 80, kForms = 92, kLongest = 40;
    constexpr uint32_t kSetup = 0x8264C3B0, kSelection = 0x8264C39C, kSave = 0x8264C2B8, kChips = 0x8264C3EC, kResident = 0x8264C2D0, kAttackTable = 0x8264C3F0;
    const Memory memory{base};
    const uint32_t menu = ctx.r3.u32;
    const bool opens = memory.get(menu + kState) == 0;
    // +20: a set for one fight, in Galaxy Mode or online.
    if (opens) editing = memory.get(memory.get(kSetup) + 20) ? 0 : GetAddedChoice(base, memory.get(kSelection) + 336);
    const auto* const form = editing ? added_form(editing) : nullptr;
    if (!form) return customize_tick.game(ctx, base);

    const auto resident = [&](uint32_t kind, uint32_t place) {  // one of the files that the game always has
        uint32_t entry = memory.get(memory.get(kResident) + 16);
        while (entry && memory.get(entry + 40) != kind) entry = memory.get(entry + 12);
        return memory.get(entry + place);
    };
    const auto part = [&](uint32_t file, uint32_t place) { return memory.get(memory.get(file + 68) + place) + memory.get(file + 48); };
    const uint32_t data = part(resident(1, 104), 112), row = data + memory.get(data + 16), names = part(resident(1, 116), 112), attack_texts = part(memory.get(resident(7, 104) + 68), 64);
    const auto [place, is_new] = all_sets().try_emplace(name_of(*form));
    if (is_new) place->second = first_sets(memory, form->id, row + form->id * 56);

    std::map<uint32_t, uint32_t> words;
    const auto record = [&](uint32_t character) { return memory.get(memory.get(kSave)) + 32 + character * 232 + 8; };
    const uint32_t items = record(form->donor), attacks = record(form->attacks);
    const Words own = std::bit_cast<Words>(place->second);
    for (uint32_t i = 0; i < own.size(); ++i) words[items + i * 4] = words[attacks + i * 4] = own[i];
    for (uint32_t word = 4; word <= 40; word += 4)  // the attacks it has at first, and what the power counts from
        for (const uint32_t character : {form->donor, form->attacks})
            if (word < 24 || word == 40) words[row + character * 56 + word] = memory.get(row + form->id * 56 + word);
    static const uint32_t text = rex::kernel::ThreadState::Get()->GetAddressSpace()->SystemHeapAlloc(text_size(kLongest), 16);
    if (text && names % 16 == 0) {
        const uint32_t name = own_text(base, names, text, form->name + (form->form_name.empty() ? "" : " " + form->form_name), kLongest);
        for (const uint32_t character : {form->donor, form->attacks}) words[memory.get(memory.get(memory.get(kChips) + 52) + 4) + character * 80 + 4] = name;
    }
    constexpr uint32_t kListed = 14;
    static const uint32_t attack_text = rex::kernel::ThreadState::Get()->GetAddressSpace()->SystemHeapAlloc(kListed * text_size(kLongest), 16);
    if (attack_text && attack_texts % 16 == 0)
        for (const auto& attack : GetAddedCharacters()->attack_names())
            if (attack.id == form->id && attack.attack < kListed)
                words[memory.get(memory.get(kAttackTable) + 8) + form->attacks * 168 + (kListed + attack.attack) * 4] = own_text(base, attack_texts, attack_text + attack.attack * text_size(kLongest), attack.name, kLongest);
    for (auto& [at, word] : words) {
        const uint32_t before = memory.get(at);
        memory.set(at, word), word = before;
    }
    PPCContext after = ctx;
    customize_tick.game(ctx, base);
    if (opens && memory.get(menu + kState) != 0) {  // it would also show the forms of the other one, with LB and RB
        const uint32_t forms = memory.get(menu + kForms);
        for (const uint32_t list : {memory.get(menu + kItemPage) + 0xA558, memory.get(menu + kAttackPage) + 728, forms + 72}) memory.set(list, form->donor), memory.set(list + 4, 1), memory.set(list + 8, form->donor);
        memory.set(forms + 112, 0), memory.set(forms + 128, 1);
        call(set_list, after, base, {memory.get(forms + 100), forms + 108});
    }
    Words now = own;
    for (uint32_t i = 0; i < now.size(); ++i)
        for (const uint32_t changed : {memory.get(items + i * 4), memory.get(attacks + i * 4)})
            if (changed != own[i]) now[i] = changed;
    for (const auto& [at, word] : words) memory.set(at, word);
    if (now == own) return;
    place->second = std::bit_cast<Sets>(now);
    save_sets();
}
Hook customize_tick{0x822FF7E8, CustomizeTick};

Hook* const all[] = {&customize_tick, &attack_page, &set_list};

}  // namespace

const CustomSet* GetCustomSet(uint32_t id, uint32_t set) {
    const auto* const form = set < 3 ? added_form(id) : nullptr;
    if (!form) return nullptr;
    const auto sets = all_sets().find(name_of(*form));
    return sets == all_sets().end() ? nullptr : &sets->second[set];
}

std::span<Hook* const> CustomSetHooks() { return all; }
