// Decides how the game can use a file made for the PS3 version. A character's files come as three: NAME_i, NAME_s and NAME_v.
#pragma once
#include <filesystem>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

#include "packed_file.h"

namespace rb2::modloader {

// A texture as described in the _s file; its pixels are in the _v file.
struct Texture {
    size_t descriptor = 0;  // where the description starts
    std::string name;
    uint32_t flags = 0, offset = 0, size = 0;
    uint16_t width = 0, height = 0, mips = 0;
    uint8_t format = 0;
};

bool is_block_format(uint8_t format);  // pixels stored as compressed blocks of 4 by 4
uint32_t half(uint32_t size);          // the next smaller size of a texture

// Something an .spr file describes: a texture (TX2D), a shader, a list of vertices (VBUF).
struct SprEntry {
    std::string type, name;
    size_t at, size;  // of its description
};
struct SprEntries {
    size_t descriptions;  // positions in a description count from here
    std::vector<SprEntry> list;
    explicit SprEntries(const Bytes& data);  // throws std::runtime_error
};

// These throw std::runtime_error with the original's text.
void check_structure(const Bytes& structure);
std::vector<Texture> read_textures(const Bytes& structure);

void write_cache_file(const std::filesystem::path& file, const Bytes& data, bool encrypted = false);  // throws std::runtime_error

// Whether `cache` has converted copies of these files, made by this version of the converter and not older than the files.
bool is_converted(std::initializer_list<std::filesystem::path> files, const std::filesystem::path& cache, std::string_view version);

struct AcceptedPs3File {
    std::string status;          // the original's word for how it is used, such as "native_ps3_direct"
    std::filesystem::path path;  // the file to use: the given one, or a converted copy in `cache`
};

// Throws std::runtime_error with the reason if the file cannot be used.
AcceptedPs3File accept_ps3_file(const std::filesystem::path& file, const std::filesystem::path& cache);

}  // namespace rb2::modloader
