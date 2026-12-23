// PlayStation symbols for the pictures of controller buttons. The Xbox 360 disc has them too, unused, next to the pictures it shows.
#pragma once
#include <map>
#include <span>
#include <string>

#include "packed_file.h"

namespace rb2::modloader {

class ButtonIcons {
public:
    // The two files of the boot archive with the pictures: number 22 has the texture packages, 23 their pixels. Throws std::runtime_error.
    ButtonIcons(const Bytes& packages, const Bytes& pixels);

    // `package` is a texture package (SPR3) in the game's memory, `pixels` what its textures are in. Buttons are known by their names.
    // Gives how many pictures it changed. Harmless when done again.
    int replace(std::span<uint8_t> package, std::span<uint8_t> pixels) const;

private:
    std::map<std::string, Bytes, std::less<>> icons_;  // 64 x 64: alpha, red, green, blue. By the game's name for the symbol
};

}  // namespace rb2::modloader
