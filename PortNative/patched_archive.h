// A game archive (.afs) in which some files come from mods. Nothing is written: it only looks different to who reads it.
#pragma once
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "character_folders.h"

namespace rb2::modloader {

// A range of bytes in a file on this computer: a whole file, or an archive inside a disc image.
struct FileRange {
    std::filesystem::path file;
    uint64_t start = 0, size = 0;
};

struct ArchivePatch {
    uint64_t size = 0;           // of the patched archive
    std::vector<uint8_t> table;  // its first bytes: the position and size of every file
    size_t replaced = 0;         // how many files come from mods
    // By position in the patched archive. The game ignores the positions in the table and adds up the sizes,
    // so everything behind a replaced file moves.
    std::map<uint64_t, FileRange> parts;
    struct Place {
        uint64_t position, size;
    };
    std::vector<Place> added;  // where the added files are; the table does not name them, because the game has no room for more
};

// `names` has the name of every file in the archive, one on each line, because the archive itself has only the start of them.
// A name can occur more than once. A mod's file with a number in front, "000012__name.zpak", then replaces that one only.
// `by_number` goes before the mods' files. The `added` files come behind the archive.
// Throws std::runtime_error if the archive cannot be read or does not fit the names.
ArchivePatch patch_archive(const FileRange& archive, const std::string& names, const std::map<std::string, Replacement>& replacements,
                           const std::map<uint32_t, std::filesystem::path>& by_number = {}, const std::vector<std::filesystem::path>& added = {});

// The contents of one file of the archive, by its number.
std::vector<uint8_t> read_archived_file(const FileRange& archive, uint32_t number);

class PatchedArchive {
public:
    explicit PatchedArchive(const ArchivePatch& patch);
    // Gives the number of bytes read, less than asked for at the end only. Throws std::runtime_error if a file cannot be read.
    size_t read(uint8_t* out, size_t count, uint64_t position);

private:
    const ArchivePatch& patch_;
    std::ifstream open_;
    std::filesystem::path open_path_;
};

}  // namespace rb2::modloader
