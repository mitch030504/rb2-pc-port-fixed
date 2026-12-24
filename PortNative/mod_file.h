// Reads the files of mods, also protected ones. A protected .rb2mod ("RB2MSEAL") is encrypted with AES-128 in counter mode, and what the
// game unpacks from it stays encrypted on the disk ("RB2MENC"), as in the original port. It is only opened in memory, to be played.
// The key is not part of this source: it is taken from the player's own copy of the original port.
#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace rb2::modloader {

constexpr const char* kOriginalProgram = "Raging Blast 2.exe";  // in the Modloader folder

// The keystream of a file: AES-128 over the file's own eight bytes and the number of the block.
class Cipher {
public:
    using Key = std::array<uint8_t, 16>;
    Cipher() = default;
    Cipher(const Key& key, const std::array<uint8_t, 8>& nonce);
    void apply(uint8_t* data, size_t count, uint64_t at) const;  // `at` is the place of `data` in the file

private:
    std::array<uint32_t, 44> round_keys_{};
    std::array<uint8_t, 8> nonce_{};
};

bool is_protected(const std::filesystem::path& rb2mod);
bool find_key(const std::filesystem::path& modloader);  // once, before the first protected file is read
bool has_key();

class ModFile {
public:
    ModFile() = default;
    explicit ModFile(const std::filesystem::path& path);
    explicit operator bool() const { return open_; }  // false if it is damaged or there is no key, too
    bool encrypted() const { return encrypted_; }
    uint64_t size() const { return size_; }
    bool read(void* out, size_t count, uint64_t at);  // everything or false

private:
    std::ifstream stream_;
    Cipher cipher_;
    uint64_t start_ = 0, size_ = 0;
    bool encrypted_ = false, open_ = false;
};

// The whole file; the stream has failed if there is none.
std::istringstream open_mod_file(const std::filesystem::path& path);

class ModFileWriter {
public:
    ModFileWriter(const std::filesystem::path& path, bool encrypted, uint64_t size);
    explicit operator bool() const { return bool(stream_); }
    bool write(const void* data, size_t count);
    bool close();  // whether all of it was written

private:
    std::ofstream stream_;
    Cipher cipher_;
    uint64_t done_ = 0;
    bool encrypted_;
};

}  // namespace rb2::modloader
