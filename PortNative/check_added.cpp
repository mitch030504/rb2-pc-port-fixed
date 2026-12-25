// check_added MODLOADER PATH... : prints the added characters, their rows in made-up fight tables, where a row of the base game
// has its own number in every byte, and the file for every path. A name of 32 characters must survive too.
#include <algorithm>
#include <cstdio>
#include <stdexcept>

#include "added_characters.h"
#include "auras.h"
#include "features.h"
#include "packed_file.h"
#include "stages.h"
#include "ultimate_items.h"

using namespace rb2::modloader;

int main(int argc, char** argv) try {
    const auto folders = scan_mod_folders(argv[1]);
    const CharacterRegistry registry = register_characters(folders.mods);
    AddedCharacters added(registry);
    for (const auto& form : added.forms()) std::printf("%u from %u: %s/%s%s%s\n", form.id, form.donor, form.name.c_str(), form.form_name.c_str(), form.first_game ? " RB1" : "", added.first_game_shaders(form.id, 2) ? " shaders" : "");

    // The tables in the game's order; those that only mods' Resident folders change have the number of the row in every byte.
    PackedFile tables{1, 16, {}};
    const std::pair<size_t, size_t> sizes[] = {{363, 8}, {50, 28}, {15, 64}, {100, 148}, {63, 52}, {1, 288}, {30, 120}, {128, 48}, {26, 44}, {111, 8}, {188, 156}, {100, 33}, {128, 64}, {89, 40}, {57, 156}, {80, 52},
                                               {100, 92}, {1, 28096}, {59, 156}, {79, 120}, {32, 16}, {22, 16}, {208, 16}, {1, 64}, {1, 64}, {1, 64}, {22, 120}, {51, 80}, {9, 156}, {385, 72}, {63, 20}};
    for (const auto& [rows, size] : sizes) {
        PackedFile::Part part{{}, "table_" + std::to_string(tables.parts.size()), {}};
        for (size_t i = 0; i < rows; ++i) part.data.insert(part.data.end(), size, uint8_t(i));
        tables.parts.push_back(std::move(part));
    }
    tables.parts[2] = {{}, "db_op_prm_resident_cancel_info.d", Bytes(15 * 64, 6)};
    tables.parts[3].name = "db_op_prm_resident_character_inf", tables.parts[11].name = "db_op_prm_resident_transformer_i";
    for (size_t i = 0; i < 100; ++i) tables.parts[11].data[i * 33 + 2] = 100;  // no second body in their movements
    tables.parts[16] = {{}, "db_op_prm_resident_skill.dat", Bytes(4 + 100 * 92, 5)};
    const PackedFile before = tables;
    PackedFile file{1, 2048, {{{}, "operate_resident_param.pak", pack(tables)}}};
    // The numbers of the Skill List's texts: 14 of name and description for each character, here the character and the attack.
    Bytes texts_of(16 + 100 * 56);
    for (size_t i = 0; i < 1400; ++i) texts_of[16 + i * 4 + 1] = uint8_t(i / 14), texts_of[16 + i * 4 + 3] = uint8_t(i % 14);
    file.parts.push_back({{}, "pause_menu_ALL_m.pak", pack(PackedFile{1, 16, {{{}, "pause_menu_param.pak", pack(PackedFile{1, 16, {{{}, "move_list_blast_exp_table.dat", texts_of}}})}}})});
    added.extend_fight_file(file);
    const PackedFile after = read_nested_file(file.parts.at(0).data);
    for (const size_t t : {3, 11}) {
        const Bytes &from = before.parts[t].data, &to = after.parts.at(t).data;
        const size_t row = from.size() / 100;
        if (after.parts[t].name != before.parts[t].name || to.size() != row * 128) throw std::runtime_error("wrong size");
        for (size_t i = 0; i < from.size(); ++i)
            if (from[i] != to[i] && std::ranges::find(added.edited(), i / row, &AddedForm::id) == added.edited().end()) throw std::runtime_error("the base game's rows changed");
        for (const auto& form : added.edited()) {
            std::printf("%u:", form.id);
            for (size_t i = 0; i < row; ++i)
                if (from[form.id * row + i] != to[form.id * row + i]) std::printf(" %zu=%u", i, to[form.id * row + i]);
            std::printf("\n");
        }
        for (const auto& form : added.forms()) {
            for (size_t i = 0; i < (row == 33 ? 22u : 19u); ++i) std::printf("%u ", to[form.id * row + i]);
            std::printf("\n");
        }
    }
    for (size_t i = 0; i < 4 + 128 * 92; ++i)
        if (const uint8_t byte = after.parts.at(16).data.at(i); byte != 5) std::printf("skill of %zu: %zu=%u\n", (i - 4) / 92, (i - 4) % 92, byte);
    for (const auto* list : {&added.edited(), &added.forms()})
        for (const auto& form : *list) {
            if (const uint8_t profile = after.parts.at(3).data.at(form.id * 148 + 141); profile >= 26) std::printf("pursuit of %u: %u\n", form.id, profile);
            if (const FormExtras* own = added.extras(form.id); own && own->move_list[13]) std::printf("move list of %u: %x %x %x\n", form.id, own->move_list[0], own->move_list[1], own->move_list[13]);
        }
    for (size_t t = 0; t < before.parts.size(); ++t) {
        const Bytes &from = before.parts[t].data, &to = after.parts.at(t).data;
        if (t == 3 || t == 11 || t == 16 || from == to) continue;
        std::printf("table %zu: %zu of %zu bytes,", t, to.size(), from.size());
        size_t changed = 0;
        for (size_t i = 0; i < to.size(); ++i)
            if ((i < from.size() ? from[i] : 0) != to[i] && ++changed <= 6) std::printf(" %zu=%u", i, to[i]);
        std::printf("\n");
    }
    for (const auto* list : {&folders.diagnostics, &registry.diagnostics, &added.diagnostics()})
        for (const auto& d : *list) std::printf("%s %s\n", d.status.c_str(), d.message.c_str());

    // The menus' table: which words of the rows differ from those of the character they come from.
    PackedFile menus{1, 16, {{{}, "game_resident_character_param.dat", Bytes(100 * 56, 1)}, {{}, "game_resident_transformer_info.dat", Bytes(100 * 33, 100)}}};
    for (size_t i = 0; i < 100 * 56; ++i) menus.parts[0].data[i] = uint8_t(i / 56);
    PackedFile menu_file{1, 2048, {{{}, "game_resident_param_m.pak", pack(menus)}}};
    added.extend_menu_file(menu_file);
    const Bytes menu = read_nested_file(menu_file.parts.at(0).data).parts.at(0).data;
    for (const auto& list : {added.edited(), added.forms()})
        for (const auto& form : list) {
            std::printf("%u:", form.id);
            for (size_t i = 0; i < 14; ++i)
                if (const uint32_t word = read_u32(menu, form.id * 56 + i * 4); word != form.donor * 0x01010101) std::printf(" %zu=%u", i, word);
            std::printf("\n");
        }
    // The names of the base game's characters, which their list has by number: 5 and 6 are forms of one character, 9 is the second form of another.
    PackedFile called{1, 16, {}};
    for (int i = 0; i < 137; ++i) called.parts.push_back({{}, "CharacterName", {0xFF, 0xFE, 'x', 0, 0, 0}});
    PackedFile language{1, 2048, {{{}, "K_CharacterName_US.pak", pack(called)}}}, main{1, 2048, {{{}, "cs_main.dat", Bytes(100 * 80)}}};
    for (const auto& [character, first] : {std::pair{5, 5}, {6, 5}, {8, 8}, {9, 8}})
        for (const auto& [at, value] : {std::pair{12, 2}, {16, first}, {20, first + 1}}) main.parts[0].data[size_t(character * 80 + at + 3)] = uint8_t(value);
    added.extend_names(language), added.extend_character_list(main);
    const auto all_names = read_nested_file(language.parts.at(0).data).parts;
    for (size_t row = 0; row < 100; ++row)
        for (const size_t at : {4, 8})
            if (const uint32_t number = read_u32(main.parts[0].data, row * 80 + at)) {
                std::printf("name %zu+%zu = %u ", row, at, number);
                for (size_t i = 2; all_names.at(number).data.at(i); i += 2) std::printf("%c", all_names[number].data[i]);
                std::printf("\n");
            }
    // The texts of the attacks: 353 of the game and the mods' behind them.
    PackedFile texts{1, 16, {}};
    for (int i = 0; i < 353; ++i) texts.parts.push_back({{}, "Skill", {0xFF, 0xFE, 'x', 0, 0, 0}});
    PackedFile screen{1, 16, {{{}, "L_Skill_US.pak", pack(texts)}, {{}, "other.spr", {1, 2}}}};
    PackedFile screen_file{1, 2048, {{{}, "battle_screen_main_US_m.pak", pack(screen)}, {{}, "other.pak", {3}}}};
    added.extend_attack_names(screen_file);
    const auto names = read_nested_file(read_nested_file(screen_file.parts.at(0).data).parts.at(0).data).parts;
    for (const AttackName& own : added.attack_names()) {
        const uint32_t number = added.attack_name(own.form->id, own.attack);
        std::printf("%u attack %u = text %u:", own.form->id, own.attack, number);
        const Bytes& text = names.at(number).data;
        for (size_t i = 0; i + 1 < text.size() && (text[i] || text[i + 1]); i += 2) std::printf(" %x", text[i] | text[i + 1] << 8);
        std::printf("\n");
    }
    std::vector<Diagnostic> wrong_stages;
    for (const auto& [number, files] : find_props(argv[1], wrong_stages)) std::printf("prop %u: %s %s %s\n", number, files[0].filename().string().c_str(), files[1].filename().string().c_str(), files[2].filename().string().c_str());
    for (const auto& song : find_songs(argv[1], wrong_stages)) std::printf("song %s\n", song.filename().string().c_str());
    for (const Aura& aura : find_auras(argv[1], wrong_stages))
        std::printf("aura %s for %zu, first %u: shape %d, heart %d, edge %g %g %g, speed %g, tips %g, raging size %g, inside %g, glow %g, ki edge %g\n", aura.name.c_str(), aura.characters.size(), aura.characters.at(0), int(aura.shape), int(aura.heart),
                    aura.edge[0], aura.edge[1], aura.edge[2], aura.speed, aura.tips, aura.raging.size, aura.inner_body[2], aura.outer_own, aura.ki_edge_light);
    const Features look = find_features(argv[1], wrong_stages);
    std::printf("features: speed %g, wind %g %g, colour %g %g %g %g, sound %zu: %g %g %g, health %g, tint %u:%u %g, drops %g %g %g %g\n", look.speed, look.wind[0], look.wind[1], look.color[0], look.color[1], look.color[2], look.color[3], look.sound.size(),
                look.sound.at(1)[0], look.sound.at(2)[0], look.sound.at(1)[1], look.hp_percent, look.tints.at(0).character, look.tints.at(0).attack, look.tints.at(0).color[1], look.drops[1][0], look.drops[1][1], look.drops[1][2], look.drops[1][3]);
    for (const auto* course : {&look.beam, &look.explosion})
        std::printf("feature planet: cut %g, impact %g %g, size %g, planet %g, colour %g, sounds %zu\n", course->freeze_at, course->impact_start, course->impact_frames, course->impact_size, course->planet_radius, course->impact_color[1], course->sounds.size());
    if (look.beam.path) {
        const auto pose = look.beam.path->at(50);
        const auto from = look.beam.path->origin();
        std::printf("feature path: eye %g %g %g, forward %.3f %.3f %.3f, up %.3f, angle %g, from %g %g %g, other %d, scale %g, own %zu, colour %u=%g, blast %g, offset %g %g, particles %g %g, signs %g %g\n", pose.eye[0], pose.eye[1], pose.eye[2], std::abs(pose.forward[0]), std::abs(pose.forward[1]), pose.forward[2], pose.up[1],
                    pose.angle, from[0], from[1], from[2], look.explosion.path.has_value(), look.scale, look.own_beams.size(), look.effect_colours.at(0).attack, look.effect_colours.at(0).cut, look.blast_size, look.beam.planet_offset, look.explosion.planet_offset,
                    look.effect_sizes.at(0).cut, look.effect_sizes.at(1).cut, look.roll_sign, look.right_sign);
    }
    for (const auto& own : look.explosions) std::printf("feature explosion %u:%u@%g\n", own.character, own.attack, own.cut);
    if (!look.beam.sounds.empty()) std::printf("feature sound at %d x%g, off %zu, rush %d, sky %d\n", look.beam.sounds[0].tick, look.beam.sounds[0].volume, look.without.size(), int(look.rush), !look.space.empty());
    for (const Stage& stage : find_stages(argv[1], wrong_stages))
        std::printf("stage %s like %u, picture %s, %llu bytes: %s %s %s\n", stage.name.c_str(), stage.base, stage.picture.filename().string().c_str(), (unsigned long long)unpacked_size(stage.scene), stage.scene.filename().string().c_str(), stage.indices.filename().string().c_str(), stage.vertices.filename().string().c_str());
    // Twice: the second time every item must have the row that the first time wrote down.
    find_ultimate_items(argv[1], std::filesystem::path(argv[1]) / "rows.txt", wrong_stages);
    std::vector<Diagnostic> again;
    const UltimateItems ultimate = find_ultimate_items(argv[1], std::filesystem::path(argv[1]) / "rows.txt", again);
    for (const UltimateText& text : ultimate.texts) std::printf("item text %u \"%s\" \"%s\"\n", text.slot, text.name.c_str(), text.description.c_str());
    for (const auto& [name, file] : ultimate.pictures) std::printf("item picture %s\n", name.c_str());
    for (const UltimateList& list : ultimate.lists) std::printf("item list %s \"%s\" \"%s\"%s\n", list.key.c_str(), list.name.c_str(), list.description.c_str(), list.in_etc ? " in Etc." : "");
    for (const UltimateItem& item : ultimate.items) {
        std::printf("item %u %s \"%s\" in %u, cost %d%s, scores %d %d %d %d, mask %x, against", item.slot, item.key.c_str(), item.name.c_str(), item.category, item.cost, item.show_cost ? "" : " (hidden)", item.scores[0], item.scores[1], item.scores[2], item.scores[3], item.masks[0]);
        for (const uint32_t slot : item.conflicts) std::printf(" %u", slot);
        for (const StatusEffect& effect : item.effects) {
            std::printf("; %u.%u.%d", effect.operation, effect.group, effect.condition ? int(*effect.condition) : -1);
            for (const auto& change : effect.changes) std::printf(" %u%+d", change.value, change.amount);
        }
        std::printf("\n");
    }
    for (const UltimateRules& rules : ultimate.rules) {
        std::printf("item rules %u: points %u, without", rules.character, rules.points.value_or(0));
        for (const uint32_t slot : rules.blocked) std::printf(" %u", slot);
        std::printf("\n");
    }
    for (const auto& d : wrong_stages) std::printf("%s %s: %s\n", d.status.c_str(), d.mod.c_str(), d.message.c_str());
    // What the fight does differently for a form.
    const Bytes& cancels = after.parts.at(2).data;
    for (const auto& list : {added.edited(), added.forms()})
        for (const auto& form : list) {
            const FormExtras* const own = added.extras(form.id);
            if (!own) continue;
            std::printf("%u extras: sounds", own->form->id);
            for (const int32_t sound : own->transformation_sounds) std::printf(" %d", sound);
            for (const auto& [name, lines] : {std::pair{"intro", &own->intro}, {"victory", &own->victory}})
                for (const auto& line : *lines) std::printf(", %s %u %u %u", name, line.opponent, line.line, line.order);
            for (const auto& q : own->quiet) std::printf(", to %u quiet %d%d%d%d", q.destination, q.start_voice, q.arrival_voice, q.start_face, q.arrival_face);
            for (const auto& [clip, sound] : own->clip_sounds) std::printf(", clip %u sound %u", clip, sound);
            for (const auto& preset : own->presets) std::printf(", preset %u items %x %x", preset.skills[0], preset.items[0], preset.items[11]);
            if (own->rules != ~0u) std::printf(", rules %x", own->rules);
            if (own->rush_source) std::printf(", rushes of %u", *own->rush_source);
            std::printf(", loop %d, cancels %u", own->whole_loop, own->cancel_row);
            if (own->cancel_row) std::printf(" of %zu: %u %u", cancels.size() / 64, cancels.at(own->cancel_row * 64) << 8 | cancels.at(own->cancel_row * 64 + 1), cancels.at(own->cancel_row * 64 + 63));
            std::printf("\n");
        }
    added.convert_pictures(std::filesystem::path(argv[1]) / "Cache" / "AddedCharacters");
    for (const auto& own : added.pictures()) {
        std::printf("picture %u %s", own.form->id, own.picture.filename().string().c_str());
        if (!own.pixels.empty()) {
            const Bytes pixels = read_packed_file(own.pixels).parts.at(0).data;
            std::printf(" %zu bytes: %08x %08x %08x", pixels.size(), read_u32(pixels, 0), read_u32(pixels, 256), read_u32(pixels, pixels.size() - 4));
        }
        std::printf("\n");
    }
    for (int i = 2; i < argc; ++i) {
        const AddedFile found = added.find(argv[i]);
        const std::string path = argv[i];
        const size_t cv = path.find("cv_");
        const auto voice = cv == std::string::npos ? std::filesystem::path{} : added.find_voice(path, "Krillin_0_" + path.substr(cv + 6, 3) + "_US.adx");
        std::printf("%s|%s\n", found.game.c_str(), (found.mod.empty() ? voice : found.mod).filename().string().c_str());
    }
} catch (const std::exception& error) {
    return std::printf("%s\n", error.what()), 1;
}
