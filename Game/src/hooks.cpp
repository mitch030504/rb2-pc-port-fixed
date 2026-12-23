#include "hooks.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <vector>

#include "mods.h"
#include "pc_menu.h"
#include "unlock.h"

// Added characters: the menus and the save file know only the base game's 100, so there an added one stands behind the
// character it starts from. In the strip of forms, up and down switch to it. Only the fight gets its own number.
namespace {

struct Hook {
    uint32_t address;
    PPCFunc* run;             // null: only to call the game's function
    PPCFunc* game = nullptr;  // the game's own function
};

// The game's memory, which is big-endian.
struct Memory {
    uint8_t* base;
    uint32_t get(uint32_t at) const { return __builtin_bswap32(*reinterpret_cast<uint32_t*>(base + at)); }
    void set(uint32_t at, uint32_t value) const { *reinterpret_cast<uint32_t*>(base + at) = __builtin_bswap32(value); }
    void set16(uint32_t at, uint16_t value) const { *reinterpret_cast<uint16_t*>(base + at) = __builtin_bswap16(value); }
    uint16_t get16(uint32_t at) const { return __builtin_bswap16(*reinterpret_cast<uint16_t*>(base + at)); }
};

const rb2::modloader::AddedForm* added_form(uint32_t id) {
    const auto* added = GetAddedCharacters();
    const uint32_t place = id - rb2::modloader::AddedCharacters::kFirst;
    return added && place < added->forms().size() ? &added->forms()[place] : nullptr;
}

// Calls a function of the game from a hook, whose own registers stay as they are.
uint32_t call(const Hook& hook, const PPCContext& ctx, uint8_t* base, std::initializer_list<uint32_t> arguments) {
    PPCContext own = ctx;
    PPCRegister* const registers[] = {&own.r3, &own.r4, &own.r5, &own.r6};
    size_t i = 0;
    for (const uint32_t argument : arguments) registers[i++]->u64 = argument;
    hook.game(own, base);
    return own.r3.u32;
}

constexpr uint32_t kCharacterArchive = 1;

// The number of the archive and the file in it, by name.
extern Hook find_file;
void FindFile(PPCContext& __restrict ctx, uint8_t* base) {
    const auto* added = GetAddedCharacters();
    if (!added) return find_file.game(ctx, base);
    char* const path = reinterpret_cast<char*>(base + ctx.r5.u32);
    if (char* const minus = std::strstr(path, "_-")) std::memmove(minus + 1, minus + 2, std::strlen(minus + 1));  // see LoadPicture
    const Memory memory{base};
    const uint32_t archive = ctx.r3.u32, number = ctx.r4.u32;
    const auto use = [&](const std::filesystem::path& mod) {
        const auto* const place = mod.empty() ? nullptr : GetAddedFile(mod);
        if (place) memory.set(archive, kCharacterArchive), memory.set(number, place->number);
        return place != nullptr;
    };
    const std::string wanted = path;
    const auto file = added->find(wanted);
    if (use(file.mod)) return;
    if (!file.game.empty()) std::memcpy(path, file.game.c_str(), file.game.size() + 1);  // never longer than it was
    find_file.game(ctx, base);
    if (!file.game.empty() && wanted.starts_with("sound")) use(added->find_voice(wanted, GetSoundName(memory.get(number))));
}
Hook find_file{0x823E0E30, FindFile};

// Where a file is, by its number: (archive, number, archive's name, ?, first sector, sectors, bytes), all but the first two to write to.
extern Hook place_of_file;
void PlaceOfFile(PPCContext& __restrict ctx, uint8_t* base) {
    const auto* const place = ctx.r3.u32 == kCharacterArchive ? GetAddedFile(ctx.r4.u32) : nullptr;
    const uint32_t sector = ctx.r7.u32, sectors = ctx.r8.u32, bytes = ctx.r9.u32;
    if (place) ctx.r4.u64 = 0;  // for what all files have in common
    place_of_file.game(ctx, base);
    if (!place || ctx.r3.s32 < 0) return;
    const Memory memory{base};
    const uint32_t archive = memory.get(0x82670960 + kCharacterArchive * 4);
    memory.set(sector, memory.get(archive + 276) + uint32_t(place->position / 2048));
    memory.set(sectors, uint32_t((place->size + 2047) / 2048));
    memory.set(bytes, uint32_t(place->size));
}
Hook place_of_file{0x82465BE0, PlaceOfFile};

// Gives a file (the object in r3) its memory. Many files have a fixed place, made for the size of the game's own file, and the
// game does not look whether they fit. A mod's bigger file gets memory of its own then, as files without a place do.
extern Hook make_room;
void MakeRoom(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t file = ctx.r3.u32, place = file + 48, room = memory.get(file + 52);
    const uint32_t size = std::max(memory.get(file + 44), memory.get(file + 84) ? memory.get(file + 92) : 0);
    if (memory.get(place) && room && size > room) memory.set(place, 0);
    make_room.game(ctx, base);
}
Hook make_room{0x823BD978, MakeRoom};

// The strip of forms on the select screen.
struct Strip {
    static constexpr uint32_t kSelection = 48, kInput = 52, kPlayer = 56, kState = 60, kScreen = 20, kOpen = 92, kCursor = 96;
};
Hook form_under_cursor{0x822B43B0, nullptr}, show_name{0x82377DE8, nullptr}, move_sound{0x822AC328, nullptr};
std::array<uint32_t, 2> chosen{};  // by both players: the number of an added form, or 0

void show(PPCContext& ctx, uint8_t* base, uint32_t strip, uint32_t character) {
    const Memory memory{base};
    const auto* form = added_form(character);
    const uint32_t names = memory.get(memory.get(memory.get(strip + Strip::kScreen) + 64) + 88);
    call(show_name, ctx, base, {names, form ? form->donor : character});
    if (form) {
        // The names are behind the first table of game_resident_param, see AddedCharacters.
        const uint32_t resident = memory.get(memory.get(0x8264C2D0) + 16);
        const uint32_t files = memory.get((memory.get(resident + 40) == 1 ? resident : memory.get(resident + 12)) + 104);
        const uint32_t tables = memory.get(files + 48) + memory.get(memory.get(files + 68) + 112);
        const uint32_t text = tables + memory.get(tables + 16) + uint32_t(rb2::modloader::AddedCharacters::kNamesAt + (form->id - rb2::modloader::AddedCharacters::kFirst) * 2 * rb2::modloader::AddedCharacters::kNameSize);
        memory.set(memory.get(names + 16) + 84, text);
        memory.set(memory.get(names + 20) + 84, form->form_name.empty() ? 0 : text + uint32_t(rb2::modloader::AddedCharacters::kNameSize));
    }
    const uint32_t row = memory.get(strip + Strip::kSelection) + memory.get(strip + Strip::kPlayer) * 12;
    memory.set(row + 104, character);  // the picture to load
    memory.set(row + 112, 0);
}

// The big picture of a player on the select screen: takes the wanted character (at 4) as the one to load (at 8), if it is below 100.
extern Hook take_picture;
void TakePicture(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t picture = ctx.r3.u32, wanted = memory.get(picture + 4), current = memory.get(picture + 8);
    const auto* form = added_form(wanted);
    if (!form || wanted == current) return take_picture.game(ctx, base);
    memory.set(picture + 4, form->donor);
    memory.set(picture + 8, uint32_t(-1));  // the character it starts from may be the current one, that is not enough here
    take_picture.game(ctx, base);
    const bool taken = memory.get(picture + 4) == uint32_t(-1);
    memory.set(picture + 8, taken ? wanted : current);
    if (!taken) memory.set(picture + 4, wanted);
}
Hook take_picture{0x82377890, TakePicture};

// Loads that picture: (loader, 0 for the left and 1 for the right side, character...). From 100 up it would always be the left one,
// so the number goes in as a negative one, and FindFile gets "chara_up_chips_r_-101_m.pak".
extern Hook load_picture;
void LoadPicture(PPCContext& __restrict ctx, uint8_t* base) {
    if (added_form(ctx.r5.u32) && ctx.r4.u32 == 1) ctx.r5.s64 = -int64_t(ctx.r5.u32);
    load_picture.game(ctx, base);
}
Hook load_picture{0x82381180, LoadPicture};

extern Hook strip_update;
void StripUpdate(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t strip = ctx.r3.u32, player = memory.get(strip + Strip::kPlayer);
    const auto* added = GetAddedCharacters();
    if (added && player < chosen.size() && memory.get(strip + Strip::kState) == 1 && memory.get(strip + Strip::kOpen)) {
        const uint32_t input = memory.get(strip + Strip::kInput), buttons = memory.get(input + 16);
        const bool up = buttons & 0x1001, down = buttons & 0x2002, other = memory.get(input + 20) || memory.get(input + 24);
        const int32_t character = int32_t(call(form_under_cursor, ctx, base, {strip}));
        if (up != down && !other && character >= 0) {
            std::vector<uint32_t> choices{uint32_t(character)};
            for (const auto& form : added->forms())
                if (form.donor == uint32_t(character)) choices.push_back(form.id);
            if (choices.size() > 1) {
                const size_t now = chosen[player] ? size_t(std::ranges::find(choices, chosen[player]) - choices.begin()) % choices.size() : 0;
                const size_t next = (now + (down ? 1 : choices.size() - 1)) % choices.size();
                chosen[player] = next ? choices[next] : 0;
                show(ctx, base, strip, choices[next]);
                call(move_sound, ctx, base, {strip});
                return;
            }
        }
    }
    strip_update.game(ctx, base);
}
Hook strip_update{0x822B36C8, StripUpdate};

// Another form, or the strip opens.
extern Hook strip_move;
void StripMove(PPCContext& __restrict ctx, uint8_t* base) {
    if (const uint32_t player = Memory{base}.get(ctx.r3.u32 + Strip::kPlayer); player < chosen.size()) chosen[player] = 0;
    strip_move.game(ctx, base);
}
Hook strip_move{0x822B41E8, StripMove};

// What a player chose is a row of 20 bytes: flags, character, form... The game copies it whole, so the added form goes with it in
// a part of the flags that the game does not use.
constexpr uint32_t kAddedShift = 16, kAddedMask = 0x7Fu << kAddedShift;
uint32_t selection_rows(const Memory& memory) { return memory.get(0x8264C39C); }

extern Hook strip_confirm;
void StripConfirm(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t player = memory.get(ctx.r3.u32 + Strip::kPlayer), row = selection_rows(memory) + 336 + player * 20;
    if (player < chosen.size()) memory.set(row, (memory.get(row) & ~kAddedMask) | chosen[player] << kAddedShift);
    strip_confirm.game(ctx, base);
}
Hook strip_confirm{0x822B3F98, StripConfirm};

// Makes the record of a fighter from such a row: (side, member, side of the row, member of the row).
extern Hook enter_fight;
void EnterFight(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t row = selection_rows(memory) + 16 + (ctx.r5.u32 * 5 + ctx.r6.u32) * 20;
    const uint32_t flags = memory.get(row);
    const uint16_t character = memory.get16(row + 4), form = memory.get16(row + 6);
    const auto* added = added_form((flags & kAddedMask) >> kAddedShift);
    if (!added || added->donor != character) return enter_fight.game(ctx, base);
    memory.set(row, flags & ~kAddedMask);
    memory.set16(row + 4, uint16_t(added->id));
    if (flags & 8) memory.set16(row + 6, uint16_t(added->id));
    enter_fight.game(ctx, base);
    memory.set(row, flags);
    memory.set16(row + 4, character);
    memory.set16(row + 6, form);
}
Hook enter_fight{0x822C3848, EnterFight};

// The list of what a fighter can turn into. The game leaves out all numbers from 100 up, so they are filled in behind it.
// Whether a form is unlocked is not asked: the save file does not know them.
Hook next_form{0x82193C78, nullptr}, form_record{0x82193988, nullptr}, loaded_record{0x821937E0, nullptr}, same_record{0x821938A0, nullptr},
    find_display{0x82193788, nullptr}, is_forbidden{0x821FD518, nullptr};
struct FormMenu {
    static constexpr uint32_t kSide = 0, kForms = 108, kLoaded = 224;
};
extern Hook form_menu;
void FormMenuBuilt(PPCContext& __restrict ctx, uint8_t* base) {
    const uint32_t menu = ctx.r3.u32;
    form_menu.game(ctx, base);
    if (!GetAddedCharacters()) return;
    const Memory memory{base};
    const uint32_t side = memory.get(menu + FormMenu::kSide), fight = memory.get(memory.get(0x8264C31C) + 60);
    const uint32_t fighter = memory.get(fight + (side + 4639) * 4), character = memory.get(fighter + 36);
    const uint32_t member = fight + 18724 + side * 47196 + memory.get(fighter + 28) * 9436;
    const uint32_t row = memory.get(fight) + memory.get(memory.get(fight) + 544) + character * 33;
    PPCContext own = ctx;
    const uint32_t record = own.r1.u32 - 512;  // room for one on the game's stack
    own.r1.u64 = record - 512;
    const uint32_t display = call(find_display, own, base, {}), icons = display ? memory.get(display + (side + 17) * 4) : 0;
    const bool shown = icons && !call(is_forbidden, own, base, {side, 374});
    for (uint32_t slot = 0; slot < 4; ++slot) {
        const uint32_t form = call(next_form, own, base, {member, slot});
        const auto* const added = added_form(form);
        if (!added) continue;
        memory.set(menu + FormMenu::kForms + slot * 4, form);
        if (shown) {  // what 82209A00 does for the others
            memory.set(icons + 7472 + slot * 4, added->icon);
            memory.set(icons + 7448, uint32_t(-1));
            memory.set(icons + 7596, 0);
            memory.set(display + 184 + side * 48 + 16 + slot * 4, added->icon);
        }
        if (base[row + 11 + slot] & 4) continue;
        PPCContext with_flag = own;
        with_flag.r7.u64 = 1;
        call(form_record, with_flag, base, {side, record, member, form});
        if (call(same_record, own, base, {call(loaded_record, own, base, {side}), record})) memory.set(menu + FormMenu::kLoaded, slot);
    }
}
Hook form_menu{0x821AF5F0, FormMenuBuilt};

// Gives the attack bar and the Skill List the fighter (24 in r3) and its attacks. Their names are known by the base game's characters.
extern Hook attack_names;
void AttackNames(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t at = ctx.r3.u32 + 24;
    const auto* const form = added_form(memory.get(at));
    if (form) memory.set(at, form->attacks);
    attack_names.game(ctx, base);
    if (form) memory.set(at, form->id);
}
Hook attack_names{0x8226B928, AttackNames};

// After a fight: marks in the save file who took part. That has room for the base game's characters only, and would write behind them.
extern Hook remember_fighters;
void RememberFighters(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    std::vector<std::pair<uint32_t, uint32_t>> changed;
    for (uint32_t side = 0; side < 2; ++side) {
        const uint32_t team = memory.get(ctx.r3.u32 + 56) + 688 + side * 3048;
        for (uint32_t member = 0; member < std::min(memory.get(team + 764), 5u); ++member) {
            const uint32_t at = team + 8 + member * 152;
            if (const auto* form = added_form(memory.get(at))) changed.emplace_back(at, form->id), memory.set(at, form->donor);
        }
    }
    remember_fighters.game(ctx, base);
    for (const auto& [at, id] : changed) memory.set(at, id);
}
Hook remember_fighters{0x82234A28, RememberFighters};

// Reads a controller, once for each of the four in every frame: (user, state) gives 0 if there is one.
uint32_t frame = 0, last_fight_frame = 0;
extern Hook read_pad;
void ReadPad(PPCContext& __restrict ctx, uint8_t* base) {
    const uint32_t user = ctx.r3.u32, state = ctx.r4.u32;
    read_pad.game(ctx, base);
    if (user == 0) ++frame;
    EditPad(user, ctx.r3.u32 ? nullptr : base + state, last_fight_frame && frame - last_fight_frame <= 2);
}
Hook read_pad{0x8248EBD0, ReadPad};

// Moves the fighters. Does not run in the pause menu.
extern Hook move_fighters;
void MoveFighters(PPCContext& __restrict ctx, uint8_t* base) {
    last_fight_frame = frame;
    move_fighters.game(ctx, base);
}
Hook move_fighters{0x82251AD8, MoveFighters};

// The save file's checksum: (pointer to the save file's pointer, 1 to write it before saving or 0 to check it after loading).
extern Hook save_checksum;
void SaveChecksum(PPCContext& __restrict ctx, uint8_t* base) {
    const bool saving = ctx.r4.u32, unlock = UnlockAll();
    uint8_t* const save = base + Memory{base}.get(ctx.r3.u32);
    if (saving && unlock) unlock_everything(save);
    save_checksum.game(ctx, base);
    if (!unlock) return;
    if (saving) UnlockedAll();
    else if (ctx.r3.u32) unlock_everything(save);
}
Hook save_checksum{0x82111EA8, SaveChecksum};

// A texture package is complete: (package). Its file is 64 bytes before +152, its pixels are at +228.
extern Hook textures_ready;
void TexturesReady(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t file = memory.get(ctx.r3.u32 + 152) - 64, pixels = memory.get(ctx.r3.u32 + 228);
    if (const auto* icons = PlayStationIcons() ? GetButtonIcons() : nullptr; icons && file != 0u - 64 && pixels) {
        const uint32_t size = 64 + memory.get(file + 20) + memory.get(file + 24) + memory.get(file + 28) + memory.get(file + 32);
        icons->replace({base + file, size}, {base + pixels, memory.get(file + 48)});
    }
    textures_ready.game(ctx, base);
}
Hook textures_ready{0x823BF058, TexturesReady};

Hook* const all[] = {&textures_ready, &save_checksum, &read_pad, &move_fighters, &find_file, &place_of_file, &make_room, &form_under_cursor, &show_name, &move_sound, &take_picture, &load_picture, &strip_update, &strip_move, &strip_confirm, &enter_fight, &next_form, &form_record, &loaded_record, &same_record, &find_display, &is_forbidden, &form_menu, &attack_names, &remember_fighters};

}  // namespace

bool InstallHooks(const GameCode& code) {
    for (Hook* hook : all) {
        const GameHook* place = code.hooks;
        while (place->address && place->address != hook->address) place++;
        if (!place->address) return false;
        hook->game = reinterpret_cast<PPCFunc*>(place->original);
        if (hook->run) __atomic_store_n(place->replacement, reinterpret_cast<void*>(hook->run), __ATOMIC_RELEASE);
    }
    return true;
}
