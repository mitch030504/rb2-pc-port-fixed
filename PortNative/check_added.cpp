// check_added MODLOADER PATH... : prints the added characters, their rows in made-up fight tables, where a row of the base game
// has its own number in every byte, and the file for every path. A name of 32 characters must survive too.
#include <algorithm>
#include <cstdio>
#include <stdexcept>

#include "added_characters.h"

using namespace rb2::modloader;

int main(int argc, char** argv) try {
    const auto folders = scan_mod_folders(argv[1]);
    const CharacterRegistry registry = register_characters(folders.mods);
    const AddedCharacters added(registry);
    for (const auto& form : added.forms()) std::printf("%u from %u: %s/%s\n", form.id, form.donor, form.name.c_str(), form.form_name.c_str());

    PackedFile tables{1, 16, {}};
    for (const auto& [name, size] : {std::pair{"db_op_prm_resident_character_inf", 148}, {"db_op_prm_resident_transformer_i", 33}}) {
        PackedFile::Part part{{}, name, {}};
        for (int i = 0; i < 100; ++i) part.data.insert(part.data.end(), size_t(size), uint8_t(i));
        tables.parts.push_back(std::move(part));
    }
    const PackedFile before = tables;
    PackedFile file{1, 2048, {{{}, "operate_resident_param.pak", pack(tables)}}};
    added.extend_fight_file(file);
    const PackedFile after = read_nested_file(file.parts.at(0).data);
    for (size_t t = 0; t < 2; ++t) {
        const Bytes &from = before.parts[t].data, &to = after.parts.at(t).data;
        const size_t row = from.size() / 100;
        if (after.parts[t].name != before.parts[t].name || to.size() != row * 128 || !std::equal(from.begin(), from.end(), to.begin())) throw std::runtime_error("the base game's rows changed");
        for (const auto& form : added.forms()) {
            for (size_t i = 0; i < std::min<size_t>(row, 19); ++i) std::printf("%u ", to[form.id * row + i]);
            std::printf("\n");
        }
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
