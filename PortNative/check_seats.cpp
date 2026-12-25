// check_seats : more added forms than the game has numbers for. Those that are needed get one, and the game's tables follow.
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <fstream>
#include <set>

#include <unistd.h>

#include "added_characters.h"

using namespace rb2::modloader;
namespace fs = std::filesystem;

int main() {
    const fs::path mods = fs::temp_directory_path() / ("check_seats" + std::to_string(getpid()));
    constexpr uint32_t kMods = 10, kForms = 6;
    for (uint32_t mod = 0; mod < kMods; ++mod) {
        const uint32_t first = 300 + mod * 10;
        const fs::path folder = mods / "Characters" / (std::to_string(first) + "_x_0");
        fs::create_directories(folder);
        std::ofstream json(folder / "character.json");
        json << R"({"schema_version": 4, "id": )" << first << R"(, "name": "Mod )" << mod << R"(", "extends": "rb2:characters/00)" << mod << R"(", "forms": [)";
        for (uint32_t form = 0; form < kForms; ++form) {
            json << (form ? ", " : "") << R"({"id": )" << first + form << R"(, "model": "rb2:characters/00)" << mod << R"(", "name": "Form )" << form << '"';
            if (mod == 1 && form == 2) json << R"(, "transformer": {"branches": [{"destination_id": 315, "ki_cost": 1, "animation": 0, "state": 0}]})";
            if (mod == 9) json << R"(, "aura": "local:aura", "aura_layout": "rb2:auras/009")";
            json << '}';
        }
        json << "]}";
        fs::create_directories(folder / "aura");
        for (uint32_t form = 0; form < kForms; ++form)
            for (const char* end : {"_m.pak", "_v.pak"}) std::ofstream(folder / "aura" / ("effect_aura_type_" + std::to_string(first + form) + end)) << "STPK";
        std::ofstream(folder / "sounds.json") << R"({"interactions": {"intro": [[305, 7], [3, 8]]}})";
    }
    const auto folders = scan_mod_folders(mods);
    const CharacterRegistry registry = register_characters(folders.mods);
    AddedCharacters added(registry);
    const auto& forms = added.forms();
    for (const auto* list : {&folders.diagnostics, &registry.diagnostics, &added.diagnostics()})
        for (const auto& d : *list) std::printf("%s %s: %s\n", d.status.c_str(), d.mod.c_str(), d.message.c_str());
    assert(forms.size() == kMods * kForms);
    for (size_t i = 0; i < forms.size(); ++i) assert(forms[i].id == (i < 27 ? 101 + i : 100));
    const auto of = [&](uint32_t number) { return &*std::ranges::find_if(forms, [&](const AddedForm& form) { return form.form->number == number; }); };

    PackedFile menus{1, 16, {{{}, "game_resident_character_param.dat", Bytes(100 * 56)}, {{}, "game_resident_character_param_un.dat", Bytes(100 * 56)}, {{}, "game_resident_transformer_info.dat", Bytes(100 * 33, 100)}}};
    for (size_t i = 0; i < 100 * 56; ++i) menus.parts[0].data[i] = menus.parts[1].data[i] = uint8_t(i / 56);
    // The movements of 2 show who it turns into, those of 3 somebody else.
    menus.parts[2].data[2 * 33 + 2] = menus.parts[2].data[2 * 33 + 3] = 9, menus.parts[2].data[3 * 33 + 2] = 54;
    PackedFile file{1, 2048, {{{}, "game_resident_param_m.pak", pack(menus)}}};
    added.extend_menu_file(file);
    Bytes tables = file.parts[0].data;  // as they are in the game's memory

    const auto check = [&] {
        assert(added.write_menu_tables(tables.data()));
        const auto parts = read_nested_file(tables).parts;
        std::set<uint32_t> numbers;
        for (const AddedForm& form : forms) {
            if (form.id == 100) continue;
            assert(form.id >= 101 && form.id <= 127 && numbers.insert(form.id).second && added.form(form.id) == &form);
            for (const int t : {0, 1})
                for (const uint32_t at : {4u, 40u, 52u}) assert(parts[t].data[form.id * 56 + at] == form.donor);
            assert(read_u32(parts[0].data, form.id * 56) == (form.form->number >= 390 ? form.id : form.donor * 0x01010101));
            const size_t name = AddedCharacters::kNamesAt + (form.id - 101) * 2 * AddedCharacters::kNameSize;
            assert(parts[0].data[name + 2 + 4 * 2] == '0' + (form.form->number - 300) / 10 && parts[0].data[name + AddedCharacters::kNameSize + 2 + 5 * 2] == '0' + form.form->number % 10);
            const AddedFile found = added.find("battle\\character\\model\\chara_" + std::to_string(form.id) + "_1p_model_m.pak");
            assert(found.game == "battle\\character\\model\\chara_00" + std::to_string(form.donor) + "_1p_model_m.pak");
        }
        assert(numbers.size() == 27);
        for (size_t i = 0; i < 100 * 56; ++i) assert(parts[0].data[i] == uint8_t(i / 56));
        return parts;
    };
    check();
    const auto turns = read_nested_file(tables).parts[2].data;
    assert(turns[of(320)->id * 33 + 2] == of(321)->id && turns[of(330)->id * 33 + 2] == 54);
    assert(added.find("battle\\character\\model\\chara_100_1p_model_m.pak").game.empty() && !added.extras(100) && !added.form(100));

    // One that has a number changes nothing. One without takes that of the one that was not needed for the longest time.
    const AddedForm* wanted[] = {of(300)};
    assert(!added.seat(wanted));
    wanted[0] = of(393);
    assert(added.seat(wanted) && of(393)->id == 102 && of(301)->id == 100 && of(300)->id == 101);
    check();
    // For a fight: all forms of both, and what they turn into, with their numbers in the rows.
    const AddedForm* fighters[] = {of(311), of(380)};
    assert(added.seat_fight(fighters, {}));
    const auto parts = check();
    for (const uint32_t first : {310, 380})
        for (uint32_t form = 0; form < kForms; ++form) assert(of(first + form)->id != 100);
    const uint8_t* const row = &parts[2].data[of(312)->id * 33];
    assert(row[0] == of(310)->id && row[3] == of(315)->id);
    assert(parts[2].data[of(380)->id * 33 + 3] == of(381)->id);
    // Lines for an opponent follow it, whether it has a number or not.
    const auto* const extras = added.extras(of(311)->id);
    assert(extras && extras->intro.size() == 2 && extras->intro[0].opponent == of(305)->id && extras->intro[1].opponent == 3);
    // Teams: each chosen one has a number, though there is no room for all that they can turn into.
    std::vector<const AddedForm*> team;
    for (uint32_t mod = 0; mod < kMods; ++mod) team.push_back(of(305 + mod * 10));
    added.seat_fight(team, {});
    for (const AddedForm* const form : team) assert(form->id != 100);
    check();
    for (uint32_t step = 0; step < 500; ++step) {
        const AddedForm* const next[] = {&forms[step * 7 % forms.size()], &forms[step * 13 % forms.size()]};
        step % 3 ? added.seat(next) : added.seat_fight(next, {});
        assert(next[0]->id != 100 && next[1]->id != 100);
        if (step % 50 == 0) check();
    }
    tables[0] = 0;
    assert(!added.write_menu_tables(tables.data()));
    fs::remove_all(mods);
    std::puts("numbers of added forms: ok");
}
