// Characters that mods add: the numbers they get in the game, their rows in the game's tables and where their files are.
#pragma once
#include <cstdint>
#include <filesystem>
#include <list>
#include <string>
#include <vector>

#include "character_registry.h"
#include "packed_file.h"

namespace rb2::modloader {

// One form of an added character. For the game each form is a character of its own.
struct AddedForm {
    uint32_t id = 0;     // in the game: 101 and up, because 100 means "nobody"
    uint32_t donor = 0;  // the base game character that the menus and the save file use for it, and that has what the mod lacks
    uint32_t icon = 0;   // the base game character whose small picture stands for it, for places that only have those
    uint32_t attacks = 0;  // the base game character whose attacks it has, for their names
    std::string name, form_name;  // form_name is empty for a character with one form
    const RegisteredForm* form = nullptr;
};

// The mod's own name for an attack of one of its forms.
struct AttackName {
    uint32_t id = 0;      // the form in the game
    uint32_t attack = 0;  // the number of the attack, as in its file's name
    std::string name;
};

// Where a file is that the game asks for by a number from 101 up.
struct AddedFile {
    std::filesystem::path mod;  // a file of the mod, or empty:
    std::string game;           // the path of the game's file to use instead
};

// The mods and the registry must stay where they are.
class AddedCharacters {
public:
    explicit AddedCharacters(const CharacterRegistry& registry);
    const std::vector<AddedForm>& forms() const { return forms_; }
    // Forms of the base game that mods give other rows; they have their own number.
    const std::vector<AddedForm>& edited() const { return edited_; }
    const std::vector<Diagnostic>& diagnostics() const { return diagnostics_; }

    // The game has these tables twice: for the menus (game_resident_param) and for fights (operate_resident_param).
    // Both get rows for the added characters. They throw std::runtime_error if the file is not what it should be.
    void extend_menu_file(PackedFile& file);
    void extend_fight_file(PackedFile& file);
    // The texts of the fight screen in one language: the mods' names of attacks go behind the game's.
    void extend_attack_names(PackedFile& file);
    const std::vector<AttackName>& attack_names() const { return attack_names_; }
    // The number of the text with the mod's name for an attack, or 0.
    uint32_t attack_name(uint32_t id, uint32_t attack) const;

    // `path` as the game asks for it, "battle\\character\\common\\chara_101_common_m.pak". Both empty for other files.
    AddedFile find(const std::string& path) const;
    // The mod's own voice for "sound\\US\\character\\cv_101502_us.adx". `name` is what the archive calls the file that find() gave,
    // such as "Goku_0_502_US.adx": mods use those names. Empty if the mod has none.
    std::filesystem::path find_voice(const std::string& path, const std::string& name) const;

    static constexpr uint32_t kGameAttackNames = 353;
    static constexpr uint32_t kFirst = 101, kLast = 127;  // ponytail: the game keeps characters in signed bytes, so 27 forms at most
    static constexpr size_t kNameSize = 64;  // the names are behind the last row of the menus' first table: for each form two, in UTF-16
    static constexpr size_t kNamesAt = (kLast + 1) * 56;

private:
    std::vector<AddedForm> forms_, edited_;
    std::list<RegisteredForm> bare_;
    std::vector<AttackName> attack_names_;
    std::vector<Diagnostic> diagnostics_;
    void read_attack_names(const AddedForm& form);
    Bytes transformer_row(const AddedForm& form) const;
    void add_transformers(Bytes& table) const;
};

}  // namespace rb2::modloader
