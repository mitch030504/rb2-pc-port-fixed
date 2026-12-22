// check_archive FILE START NAMES MODLOADER OUT: the archive begins at START in FILE, as in a disc image;
// writes the archive as the game sees it, read in pieces of different sizes.
#include <cstdio>
#include <iterator>

#include "patched_archive.h"

int main(int argc, char** argv) try {
    if (argc != 6) return std::fprintf(stderr, "usage: check_archive FILE START NAMES MODLOADER OUT\n"), 2;
    std::ifstream file(argv[3], std::ios::binary);
    const std::string names{std::istreambuf_iterator<char>(file), {}};
    const uint64_t start = std::stoull(argv[2]);
    const auto patch = rb2::modloader::patch_archive({argv[1], start, std::filesystem::file_size(argv[1]) - start}, names, rb2::modloader::scan_mod_folders(argv[4]).replacements);
    rb2::modloader::PatchedArchive archive(patch);
    std::ofstream out(argv[5], std::ios::binary);
    std::vector<uint8_t> piece(100000);
    for (uint64_t at = 0, step = 1; at < patch.size; step = step * 7 % 99991 + 1) {
        const size_t got = archive.read(piece.data(), step, at);
        out.write(reinterpret_cast<const char*>(piece.data()), std::streamsize(got));
        at += got;
    }
    return archive.read(piece.data(), 1, patch.size) != 0;
} catch (const std::exception& error) {
    return std::printf("%s\n", error.what()), 1;
}
