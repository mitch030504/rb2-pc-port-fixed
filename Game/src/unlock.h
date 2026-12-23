#pragma once
// What is unlocked in the game's save file. The numbers are bits, one for each thing that can be unlocked, in the words the game keeps them in.
#include <cstdint>
#include <utility>

// For each character, at 32 + 232 * character: bit 0 is the character, the others are its attacks and outfits.
constexpr uint32_t kUnlockedCharacters[100] = {
    0x018FFEFF, 0x0181FEFF, 0x0181FEFF, 0x0181FEFF, 0x0180FE1F, 0x01807607, 0x01807E07, 0x0181FE07, 0x0180CE07, 0x0180EE07,
    0x0180EE07, 0x0181FE07, 0x0180EE0F, 0x0180FA07, 0x0181F607, 0x01807E07, 0x0180FE0F, 0x0180FE07, 0x0181FE07, 0x0180FE07,
    0x0180FE07, 0x0180FE07, 0x0180FE07, 0x0180FE07, 0x0181DE07, 0x0183FE07, 0x0180FE07, 0x01807E07, 0x01807E07, 0x01807E07,
    0x01807E07, 0x01807E07, 0x01807E07, 0x0180F607, 0x01807E07, 0x0181FE07, 0x01807E07, 0x0180FE07, 0x01807E07, 0x01807E07,
    0x01807E07, 0x0180FA07, 0x01807E07, 0x0180FE07, 0x0180FE07, 0x01807A07, 0x01807E07, 0x01807A07, 0x01807E07, 0x0181FE07,
    0x01807E07, 0x0187AE07, 0x0180FE07, 0x01807E07, 0x01807E07, 0x01807E0F, 0x0180EE07, 0x0180F607, 0x0181F607, 0x01807E07,
    0x0181FE07, 0x0180F607, 0x0183DE07, 0x0181FE07, 0x0181FE07, 0x0181FE07, 0x0187CE07, 0x01807E07, 0x01807E07, 0x0181BE07,
    0x0181DE07, 0x01803E07, 0x01803E07, 0x0181FE07, 0x01803E07, 0x0183FE07, 0x01807E07, 0x0181FE07, 0x0180FE07, 0x01807E07,
    0x0180FE07, 0x0181FE07, 0x01807E07, 0x01807E07, 0x0180FE07, 0x01807E07, 0x0181FE07, 0x0183FE07, 0x01807E07, 0x01807E07,
    0x01807E07, 0x01803E07, 0x0180FE07, 0x01807E07, 0x01803E07, 0x01803E07, 0x0180FE07, 0x01803E07, 0x01803E07, 0x0180FE07,
};

// Place in the save file, bits: items, music (23272), stages (23280), the museum (from 23288), and more of the same kind.
constexpr std::pair<uint32_t, uint32_t> kUnlockedRest[] = {
    {23232, 0xE7FFFFFF}, {23236, 0xFFFFFBFD}, {23240, 0x33BFFE5E}, {23244, 0x9F9FFDF8}, {23248, 0x94D3FBFF}, {23252, 0x7FFFFFFF},
    {23256, 0x0C002E00}, {23260, 0xFC001800}, {23264, 0x003E01FF}, {23276, 0xFFFFFFDF}, {23280, 0x00003FFF}, {23288, 0xFFFFFFFF},
    {23292, 0xFFFFFFFF}, {23296, 0xFFFFFFFF}, {23300, 0xFFFFFFFF}, {23304, 0xFFFFFFFF}, {23308, 0xFFFFFFFF}, {23312, 0xFFFFFFFF},
    {23316, 0xFFFFFFFF}, {23320, 0xFFFFFFFF}, {23324, 0xFFFFFFFF}, {23328, 0xFFFFFFFF}, {23332, 0xFFFFFFFF}, {23336, 0x00003FFF},
    {23340, 0xFFFFFFFF}, {23352, 0x0000003F}, {23424, 0xFFFFFFFF}, {23428, 0xFFFFFFFF}, {23432, 0x00000003}, {23436, 0xFFFFFFFF},
    {23440, 0x000FFFFF}, {23444, 0x00007FFF}, {23448, 0x0000001F},
};

// Adds all of that to a save file in memory. What the player has reached stays as it is.
inline void unlock_everything(uint8_t* save) {
    const auto add = [save](uint32_t at, uint32_t bits) {
        for (int i = 0; i < 4; ++i) save[at + i] |= uint8_t(bits >> (24 - 8 * i));
    };
    for (uint32_t i = 0; i < 100; ++i) add(32 + 232 * i, kUnlockedCharacters[i]);
    for (const auto& [at, bits] : kUnlockedRest) add(at, bits);
}
