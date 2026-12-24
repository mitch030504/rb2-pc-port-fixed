#include "ultimate_items.h"

#include <algorithm>
#include <array>
#include <cstdint>

#include <rex/kernel/heap.h>
#include <rex/kernel/thread_state.h>
#include <rex/logging/log_category.h>

#include "mods.h"

namespace {

using rb2::modloader::StatusEffect;
using rb2::modloader::UltimateItem;

constexpr uint32_t kItems = UltimateItem::kGameItems, kRow = 0x54, kNone = 0xFFFFFFFF;

const std::vector<UltimateItem>& items() { return GetUltimateItems().items; }

// The rows with name, description, cost, scores and effects are always in memory.
void fill_rows(const Memory& memory, uint32_t resident) {
    const uint32_t file = resident ? memory.get(resident + 0x68) : 0, data = file ? memory.get(memory.get(file + 0x44) + 0x70) + memory.get(file + 0x30) : 0;
    if (!data) return;
    const uint32_t rows = memory.get(data + 0x1F0) + data;
    constexpr uint32_t kShown = 2;  // the game only asks for 1, which hides an item. This also tells whether the rows are filled.
    if (items().empty() || memory.get(rows + items().front().slot * kRow + 32) == kShown) return;
    for (const UltimateItem& item : items()) {
        const uint32_t row = rows + item.slot * kRow;
        memory.set(row + 8, uint32_t(item.cost));
        memory.set(row + 32, kShown);
        if (item.of_game) continue;
        memory.set(row + 12, item.category);
        for (uint32_t i = 0; i < 4; ++i) memory.set(row + 16 + i * 4, uint32_t(item.scores[i]));
        for (uint32_t i = 0; i < 12; ++i) memory.set(row + 36 + i * 4, item.masks[i]);
    }
    REXLOG_INFO("mods: {} items for Ultimate Customize", items().size());
}

void FindResident(PPCContext& __restrict ctx, uint8_t* base);
Hook find_resident{0x82178E70, FindResident};
void FindResident(PPCContext& __restrict ctx, uint8_t* base) {
    find_resident.game(ctx, base);
    fill_rows({base}, ctx.r3.u32);
}

// The menu's own tables, which it reads again each time it opens.
void fill_menu(PPCContext& ctx, uint8_t* base) {
    constexpr uint32_t kCategories = 9, kLongestList = 50, kLongestName = 40, kLongestText = 200, kConflicts = 128;
    const Memory memory{base};
    const uint32_t menu = ctx.r4.u32, texts = ctx.r6.u32 + memory.get(ctx.r6.u32 + 0x40);
    const uint32_t order = menu + memory.get(menu + 0x580), characters = menu + memory.get(menu + 0x4F0), conflicts = menu + memory.get(menu + 0x520), points = menu + memory.get(menu + 0x550);
    const uint32_t resident = call(find_resident, ctx, base, {});
    fill_rows(memory, resident);
    const uint32_t file = memory.get(resident + 0x68), data = memory.get(memory.get(file + 0x44) + 0x70) + memory.get(file + 0x30), rows = memory.get(data + 0x1F0) + data;

    std::array<uint32_t, kCategories> length{};
    for (const UltimateItem& item : items()) memory.set(order + item.slot * 12 + 4, kNone);  // the menu opens more than once with the same tables
    for (uint32_t i = 0; i < kItems; ++i)
        if (const uint32_t category = memory.get(order + i * 12 + 4); category < kCategories) length[category] = std::max(length[category], memory.get(order + i * 12 + 8) + 1);

    // A text's number leads to an entry with the way to the text. Ours are numbers behind the last one that lead into our own memory.
    constexpr uint32_t kText = 16 + 2 * (kLongestName + 2) + 12, kDescription = 16 + 2 * (kLongestText + 2) + 12;
    static_assert(kText % 16 == 0 && kDescription % 16 == 0);
    static const uint32_t room = items().empty() ? 0 : rex::kernel::ThreadState::Get()->GetAddressSpace()->SystemHeapAlloc(uint32_t(items().size()) * (kText + kDescription), 16);
    const auto put_text = [&](uint32_t at, const std::string& text, uint32_t longest) {
        constexpr uint32_t kThird = 0xAAAAAAB, kAll = 0xFFFFFFF;  // 48 * number = the distance, in 32 bits
        write_text(base, at + 16, text, longest);
        memory.set(at, at + 16 - texts);
        return ((at - 16 - texts) / 16 * kThird) & kAll;
    };
    const uint32_t save = memory.get(memory.get(0x8264C2B8));
    for (size_t i = 0; i < items().size(); ++i) {
        const UltimateItem& item = items()[i];
        const uint32_t row = rows + item.slot * kRow, at = room + uint32_t(i) * (kText + kDescription);
        if (length[item.category] >= kLongestList) {
            REXLOG_WARN("mods: no room for {} in its list", item.key);
            continue;
        }
        memory.set(order + item.slot * 12 + 4, item.category);
        memory.set(order + item.slot * 12 + 8, length[item.category]++);
        if (room && texts % 16 == 0) {
            if (!item.name.empty()) memory.set(row, put_text(at, item.name, kLongestName));
            if (!item.description.empty()) memory.set(row + 4, put_text(at + kText, item.description, kLongestText));
        }
        if (!item.of_game || !item.selectable)
            for (uint32_t word = 0; word < 4; ++word) memory.set(characters + item.slot * 20 + 4 + word * 4, item.selectable ? kNone : 0);
        if (const uint32_t bits = save + 0x20 + (0x16A8 + item.slot / 32) * 4; item.acquired) memory.set(bits, memory.get(bits) | 1u << item.slot % 32);
    }
    const auto exclude = [&](uint32_t one, uint32_t other) {
        for (uint32_t i = 0; i < kItems; ++i) {
            const uint32_t list = conflicts + i * (4 + kConflicts * 4);
            if (memory.get(list) != one) continue;
            for (uint32_t cell = list + 4; cell < list + 4 + kConflicts * 4; cell += 4) {
                if (memory.get(cell) == other) return;
                if (memory.get(cell) == kNone) return memory.set(cell, other);
            }
        }
    };
    for (const UltimateItem& item : items())
        for (const uint32_t other : item.conflicts) exclude(item.slot, other), exclude(other, item.slot);
    for (const auto& rules : GetUltimateItems().rules) {
        if (rules.points) memory.set(points + rules.character * 8 + 4, *rules.points);
        for (const uint32_t slot : rules.blocked) {
            const uint32_t word = characters + slot * 20 + 4 + rules.character / 32 * 4;
            memory.set(word, memory.get(word) & ~(1u << rules.character % 32));
        }
    }
}

template <Hook* kHook>
void OpenMenu(PPCContext& __restrict ctx, uint8_t* base) {
    if (!items().empty() || !GetUltimateItems().rules.empty()) fill_menu(ctx, base);
    kHook->game(ctx, base);
}
extern Hook open_items, open_list;
Hook open_items{0x82303500, OpenMenu<&open_items>}, open_list{0x8230E470, OpenMenu<&open_list>};

// In a fight: the values of a fighter have its chosen items at +0x34 and the effects that are left of them at +0x2324.
template <typename Use>
void each_chosen(const Memory& memory, uint32_t values, Use&& use) {
    for (const UltimateItem& item : items())
        if (!item.of_game && memory.get(values + 0x34 + item.slot / 32 * 4) >> item.slot % 32 & 1)
            for (const StatusEffect& effect : item.effects) use(effect);
}

void CancelEffects(PPCContext& __restrict ctx, uint8_t* base);
Hook cancel_effects{0x821FBCD8, CancelEffects};  // (values of a fighter, of the opponent)
void CancelEffects(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t own = ctx.r3.u32, opponent = ctx.r4.u32;
    cancel_effects.game(ctx, base);
    if (!own || !opponent) return;
    const auto take_away = [&](const StatusEffect& effect) {
        for (uint32_t i = 0; i < effect.masks.size(); ++i) memory.set(own + 0x2324 + i * 4, memory.get(own + 0x2324 + i * 4) & ~effect.masks[i]);
    };
    each_chosen(memory, opponent, take_away);
    each_chosen(memory, own, [&](const StatusEffect& effect) {
        if (effect.operation == 1) take_away(effect);
    });
}

void ApplyEffects(PPCContext& __restrict ctx, uint8_t* base);
Hook apply_effects{0x821FBFA0, ApplyEffects};  // (values of a fighter)
void ApplyEffects(PPCContext& __restrict ctx, uint8_t* base) {
    constexpr uint32_t kPerItem = 26;  // with this condition an effect counts once for every chosen item
    const Memory memory{base};
    const uint32_t values = ctx.r3.u32;
    apply_effects.game(ctx, base);
    if (!values) return;
    each_chosen(memory, values, [&](const StatusEffect& effect) {
        const uint32_t times = effect.condition == kPerItem ? memory.get(values + 100) : 1;
        for (const auto& change : effect.changes) {
            const uint32_t at = values + (effect.group * 0x39 + change.value + 0x1A) * 4;
            memory.set(at, memory.get(at) + uint32_t(change.amount) * times);
        }
        if (effect.condition) base[values + 0x2354 + effect.group * 8 + *effect.condition / 8] |= uint8_t(1u << *effect.condition % 8);
    });
}

Hook* const all[] = {&find_resident, &open_items, &open_list, &cancel_effects, &apply_effects};

}  // namespace

std::span<Hook* const> UltimateItemHooks() { return all; }
