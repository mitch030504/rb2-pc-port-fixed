// Reads the game's packed files: STPK (a list of files) and STPZ (the same, compressed). Used by .pak and .zpak.
#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace rb2::modloader {

using Bytes = std::vector<uint8_t>;

struct PackedFile {
    uint32_t version = 0;
    uint32_t alignment = 0;
    struct Part {
        uint32_t extra[2]{};  // meaning unknown; kept as they are
        std::string name;
        Bytes data;
    };
    std::vector<Part> parts;
};

// Big-endian numbers, as both consoles store them. Reading past the end gives 0, as in the original.
uint32_t read_u32(const Bytes& data, size_t at);
uint16_t read_u16(const Bytes& data, size_t at);
void write_u32(Bytes& data, size_t at, uint32_t value);

// Throws std::runtime_error with the original's text. Not included: protected files.
PackedFile read_packed_file(const std::filesystem::path& file);
PackedFile read_packed_data(const Bytes& data);
uint64_t unpacked_size(const std::filesystem::path& file);  // of its data, from the first bytes only; 0 when it is not a packed file
PackedFile read_nested_file(const Bytes& data);  // for one inside another: these are never compressed

// Not compressed; the game reads that too.
Bytes pack(const PackedFile& packed);

// Gives a file of one of the game's own archives by its name, such as "map_03_i.zpak", or throws std::runtime_error.
using DiscFile = std::function<Bytes(const std::string& name)>;

}  // namespace rb2::modloader
