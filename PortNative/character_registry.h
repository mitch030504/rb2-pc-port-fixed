// Decides which mod gets which character ID, form number and costume, once all mod folders are known.
// Not included: working out the final source of each part of a character for the game itself.
#pragma once
#include <cstdint>
#include <map>
#include <tuple>
#include <utility>
#include <vector>

#include "character_folders.h"

namespace rb2::modloader {

struct RegisteredForm {
    uint32_t character = 0;  // ID of the character it belongs to
    uint32_t index = 0;      // 0 for the form the character starts in
    uint32_t number = 0;     // the form's own ID, which its files are named after
    const AcceptedMod* mod = nullptr;
    const Transformer* transformer = nullptr;  // none, or refused: it leads to a form of another character
};

// All pointers point into the list of mods the registry was made from.
struct CharacterRegistry {
    std::map<uint32_t, const AcceptedMod*> added;
    std::map<uint32_t, std::vector<const AcceptedMod*>> edited;  // base game characters; the last mod wins
    std::vector<RegisteredForm> forms;                          // of added characters, and of edited ones that list their forms
    std::map<std::pair<uint32_t, uint32_t>, const AcceptedMod*> transformations;            // character, form index
    std::map<std::tuple<uint32_t, uint32_t, uint32_t>, const AcceptedMod*> costumes;  // character, form index, costume
    std::vector<Diagnostic> diagnostics;
};

CharacterRegistry register_characters(const std::vector<AcceptedMod>& mods);

}  // namespace rb2::modloader
