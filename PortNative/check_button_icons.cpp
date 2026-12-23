// Test of button_icons.cpp: check_button_icons FILE_22 FILE_23 OUT, two files of the player's boot archive. Writes the changed pixels to OUT.
#include "button_icons.h"

#include <cstdio>
#include <fstream>
#include <iterator>

using namespace rb2::modloader;

static Bytes read(const char* name) {
    std::ifstream file(name, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

int main(int, char** arguments) {
    const Bytes packages = read(arguments[1]), pixels = read(arguments[2]);
    const ButtonIcons icons(packages, pixels);
    PackedFile a = read_packed_data(packages), b = read_packed_data(pixels);
    a = read_nested_file(a.parts[5].data), b = read_nested_file(b.parts[3].data);
    Bytes& package = a.parts[0].data;
    Bytes& textures = b.parts[0].data;
    const int first = icons.replace(package, textures);
    const Bytes once = textures;
    const int again = icons.replace(package, textures);
    const int cut = icons.replace(std::span(package).first(package.size() / 2), textures), none = icons.replace(package, std::span(textures).first(100));
    std::ofstream(arguments[3], std::ios::binary).write(reinterpret_cast<const char*>(textures.data()), std::streamsize(textures.size()));
    const bool good = first == 16 && again == 16 && once == textures && cut < 16 && none == 0;
    std::printf("%s: %d pictures\n", good ? "as expected" : "WRONG", first);
    return !good;
}
