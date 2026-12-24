// Characters that mods add: the numbers they get in the game, their rows in the game's tables and where their files are.
#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <list>
#include <map>
#include <span>
#include <string>
#include <vector>

#include "character_registry.h"
#include "packed_file.h"
#include "resident_tables.h"

namespace rb2::modloader {

// One form of an added character. For the game each form is a character of its own.
struct AddedForm {
    uint32_t id = 0;     // in the game: 101 and up, because 100 means "nobody"
    uint32_t donor = 0;  // the base game character that the menus and the save file use for it, and that has what the mod lacks
    uint32_t icon = 0;   // the base game character whose small picture stands for it, for places that only have those
    uint32_t attacks = 0;  // the base game character whose attacks it has, for their names
    std::string name, form_name;  // form_name is empty for a character with one form
    const RegisteredForm* form = nullptr;
    bool first_game = false;  // of Raging Blast 1, says the mod: its select tab is "RB1"
};

// A mod's own picture (.png) in the place of one that the game has for each character.
struct OwnPicture {
    uint32_t id = 0;     // the form in the game
    std::string prefix;  // of the game's file: "chara_up_chips_l_"
    uint32_t width = 0, height = 0;
    std::filesystem::path picture;
    std::filesystem::path pixels;  // the game's kind of file, once convert_pictures() has written it
};

// The mod's own name for an attack of one of its forms.
struct AttackName {
    uint32_t id = 0;      // the form in the game
    uint32_t attack = 0;  // the number of the attack, as in its file's name
    std::string name;
};

// What the fight does differently for a form. Most of it is in small files: sounds.json, cancels.json, transformation.json.
struct FormExtras {
    struct Line {
        uint32_t opponent = 0;  // its number in the game
        uint32_t line = 0, order = 1;  // order 2: the opponent speaks first
    };
    // From character.json: what the game leaves out when it turns into this one, because the mod's animation has its own.
    struct Quiet {
        uint32_t destination = 0;
        bool start_voice = false, arrival_voice = false, start_face = false, arrival_face = false;
    };
    // From character.json: the attacks and items of the game's own set and of the three that the player can choose.
    struct Preset {
        std::array<uint32_t, 5> skills{};
        std::array<uint32_t, 12> items{};  // bits
    };
    uint32_t id = 0;
    std::vector<Preset> presets;  // none or 4
    uint32_t rules = ~0u;         // bits: the limited selections in which it may be chosen
    std::vector<Quiet> quiet;
    std::vector<int32_t> transformation_sounds;  // for each effect of a transformation: whose sounds it has. 11 is none, below 0 its own
    std::vector<Line> intro, victory;
    std::vector<uint16_t> cancels;  // which action may break off which: 32 sets of bits
    uint32_t cancel_row = 0;        // where these are in the game's table
    std::map<uint32_t, uint32_t> clip_sounds;  // a sound of the common bank for a movement
    bool whole_loop = false;        // the waiting part of a transformation plays to its end
    std::array<uint32_t, 14> move_list{};  // for the Skill List: numbers of the texts with name (upper half) and description of each attack; all 0 if the mod has none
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

    // Writes the mods' pictures into the folder in the game's format. What cannot be read is in diagnostics().
    void convert_pictures(const std::filesystem::path& cache);
    const std::vector<OwnPicture>& pictures() const { return pictures_; }

    // Null if there is nothing.
    const FormExtras* extras(uint32_t id) const;
    // What the mod calls a costume (from 1 up) of an added or changed character, or empty.
    std::string costume_name(uint32_t id, uint32_t costume) const;
    // Whether the mod wants the shaders of Raging Blast 1 for it.
    bool first_game_shaders(uint32_t id, uint32_t costume) const;

    // `path` as the game asks for it, "battle\\character\\common\\chara_101_common_m.pak". Both empty for other files.
    AddedFile find(const std::string& path) const;
    // The mod's own voice for "sound\\US\\character\\cv_101502_us.adx". `name` is what the archive calls the file that find() gave,
    // such as "Goku_0_502_US.adx": mods use those names. Empty if the mod has none.
    std::filesystem::path find_voice(const std::string& path, const std::string& name) const;

    static constexpr uint32_t kGameAttackNames = 353, kGameCancelRows = 15;
    static constexpr uint32_t kFirst = 101, kLast = 127;  // ponytail: the game keeps characters in signed bytes, so 27 forms at most
    static constexpr size_t kNameSize = 64;  // the names are behind the last row of the menus' first table: for each form two, in UTF-16
    static constexpr size_t kNamesAt = (kLast + 1) * 56;

private:
    std::vector<AddedForm> forms_, edited_;
    std::list<RegisteredForm> bare_;
    std::vector<AttackName> attack_names_;
    std::vector<FormExtras> extras_;
    std::vector<OwnPicture> pictures_;
    std::vector<Diagnostic> diagnostics_;
    void read_extras(const AddedForm& form);
    void read_pictures(const AddedForm& form);
    std::vector<std::filesystem::path> folders_of(const AddedForm& form) const;
    bool change_row(const AddedForm& form, const std::string& name, Bytes& table, size_t at, std::span<const uint8_t> game, size_t size, std::span<const RowField> fields, uint32_t source);
    void read_move_lists(const PackedFile& file);
    uint8_t number_in_game(uint32_t in_mod) const;
    std::string costume_text(uint32_t id, uint32_t costume, std::map<uint32_t, std::string> Form::*texts) const;
    void read_attack_names(const AddedForm& form);
    Bytes transformer_row(const AddedForm& form) const;
    void add_transformers(Bytes& table) const;
};

}  // namespace rb2::modloader
