#include "mod_file.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <optional>
#include <random>
#include <string_view>
#include <vector>

namespace rb2::modloader {
namespace {

constexpr std::string_view kProtected("RB2MSEAL\1", 9), kUnpacked("RB2MENC\1", 8);
std::optional<Cipher::Key> key;

struct Tables {
    std::array<uint8_t, 256> box{};
    std::array<uint32_t, 256> round{};  // the substituted byte times 2, 1, 1, 3
};
constexpr Tables tables = [] {
    Tables made;
    uint8_t p = 1, q = 1;  // p runs through all numbers but 0, q is 1 / p
    do {
        p = uint8_t(p ^ p << 1 ^ (p & 0x80 ? 0x1b : 0));
        q ^= uint8_t(q << 1), q ^= uint8_t(q << 2), q ^= uint8_t(q << 4);
        if (q & 0x80) q ^= 9;
        made.box[p] = uint8_t(q ^ std::rotl(q, 1) ^ std::rotl(q, 2) ^ std::rotl(q, 3) ^ std::rotl(q, 4) ^ 0x63);
    } while (p != 1);
    made.box[0] = 0x63;
    for (int i = 0; i < 256; ++i) {
        const uint32_t one = made.box[size_t(i)], two = (one << 1 ^ (one & 0x80 ? 0x1b : 0)) & 0xff;
        made.round[size_t(i)] = two << 24 | one << 16 | one << 8 | (two ^ one);
    }
    return made;
}();

uint32_t big(const uint8_t* at) { return uint32_t(at[0]) << 24 | at[1] << 16 | at[2] << 8 | at[3]; }
uint64_t little(const uint8_t* at, int bytes) {
    uint64_t value = 0;
    for (int i = bytes; i--;) value = value << 8 | at[i];
    return value;
}

void encrypt(const std::array<uint32_t, 44>& keys, uint8_t* block) {
    uint32_t s[4], t[4];
    for (int i = 0; i < 4; ++i) s[i] = big(block + 4 * i) ^ keys[size_t(i)];
    const auto byte = [&](int word, int shift) { return s[word & 3] >> shift & 0xff; };
    for (size_t round = 1; round < 10; ++round) {
        for (int i = 0; i < 4; ++i)
            t[i] = tables.round[byte(i, 24)] ^ std::rotr(tables.round[byte(i + 1, 16)], 8) ^ std::rotr(tables.round[byte(i + 2, 8)], 16) ^
                   std::rotr(tables.round[byte(i + 3, 0)], 24) ^ keys[round * 4 + size_t(i)];
        std::copy_n(t, 4, s);
    }
    for (int i = 0; i < 4; ++i) {
        const uint32_t word = keys[40 + size_t(i)] ^ (uint32_t(tables.box[byte(i, 24)]) << 24 | tables.box[byte(i + 1, 16)] << 16 | tables.box[byte(i + 2, 8)] << 8 | tables.box[byte(i + 3, 0)]);
        for (int k = 0; k < 4; ++k) block[4 * i + k] = uint8_t(word >> (24 - 8 * k));
    }
}

}  // namespace

Cipher::Cipher(const Key& key, const std::array<uint8_t, 8>& nonce) : nonce_(nonce) {
    for (size_t i = 0; i < 4; ++i) round_keys_[i] = big(&key[4 * i]);
    uint8_t constant = 1;
    for (size_t i = 4; i < round_keys_.size(); ++i) {
        uint32_t word = round_keys_[i - 1];
        if (i % 4 == 0) {
            word = std::rotl(word, 8);
            word = uint32_t(tables.box[word >> 24] ^ constant) << 24 | tables.box[word >> 16 & 0xff] << 16 | tables.box[word >> 8 & 0xff] << 8 | tables.box[word & 0xff];
            constant = uint8_t(constant << 1 ^ (constant & 0x80 ? 0x1b : 0));
        }
        round_keys_[i] = round_keys_[i - 4] ^ word;
    }
}

void Cipher::apply(uint8_t* data, size_t count, uint64_t at) const {
    uint8_t block[16];
    for (size_t done = 0; done < count;) {
        const uint64_t number = (at + done) / 16;
        const size_t from = size_t((at + done) % 16), here = std::min(16 - from, count - done);
        std::ranges::copy(nonce_, block);
        for (int i = 0; i < 8; ++i) block[8 + i] = uint8_t(number >> (56 - 8 * i));
        encrypt(round_keys_, block);
        for (size_t i = 0; i < here; ++i) data[done + i] ^= block[from + i];
        done += here;
    }
}

bool is_protected(const std::filesystem::path& rb2mod) {
    char start[8] = {};
    return std::ifstream(rb2mod, std::ios::binary).read(start, 8) && kProtected.starts_with(std::string_view(start, 8));
}

bool find_key(const std::filesystem::path& modloader) {
    if (key) return true;
    std::ifstream stream(modloader / kOriginalProgram, std::ios::binary);
    const std::string program{std::istreambuf_iterator<char>(stream), {}};
    // The two marks and the key are beside each other in the original's constants, in 1.0.0 as in 1.0.17.
    const size_t at = program.find(std::string(kUnpacked) + std::string(kProtected.substr(0, 8)));
    if (at == program.npos || program.size() - at < 32) return false;
    std::memcpy(key.emplace().data(), program.data() + at + 16, 16);
    return true;
}
bool has_key() { return key.has_value(); }

ModFile::ModFile(const std::filesystem::path& path) : stream_(path, std::ios::binary) {
    std::error_code error;
    const uint64_t whole = std::filesystem::file_size(path, error);
    if (!stream_ || error) return;
    const auto get = [&](uint64_t at, uint8_t* out, size_t count) { return at <= whole && count <= whole - at && stream_.seekg(std::streamoff(at)) && stream_.read(reinterpret_cast<char*>(out), std::streamsize(count)); };
    uint8_t start[9] = {};
    const std::string_view text(reinterpret_cast<const char*>(start), sizeof start);
    const bool unpacked = get(0, start, 8) && text.starts_with(kUnpacked), sealed = !unpacked && text.starts_with(kProtected.substr(0, 8));
    if (!unpacked && !sealed) {
        stream_.clear();
        size_ = whole, open_ = true;
        return;
    }
    encrypted_ = true;
    uint64_t at = 8;
    if (sealed) {  // the description and the picture for the mod manager are in front, each behind its size
        if (!get(0, start, 9) || text != kProtected) return;
        at = 9;
        for (int i = 0; i < 2; ++i) {
            uint8_t size[4];
            if (!get(at, size, 4)) return;
            at += 4 + little(size, 4);
        }
    }
    std::array<uint8_t, 8> nonce;
    uint8_t size[8];
    if (!get(at, nonce.data(), 8) || !get(at + 8, size, 8) || little(size, 8) > whole - at - 16 || !key) return;
    start_ = at + 16, size_ = little(size, 8), cipher_ = Cipher(*key, nonce), open_ = true;
}

bool ModFile::read(void* out, size_t count, uint64_t at) {
    if (!open_ || at > size_ || count > size_ - at) return false;
    stream_.clear();
    if (!stream_.seekg(std::streamoff(start_ + at)) || !stream_.read(static_cast<char*>(out), std::streamsize(count))) return false;
    if (encrypted_) cipher_.apply(static_cast<uint8_t*>(out), count, at);
    return true;
}

std::istringstream open_mod_file(const std::filesystem::path& path) {
    ModFile file(path);
    std::string data(size_t(file.size()), '\0');
    const bool good = file.read(data.data(), data.size(), 0);
    std::istringstream stream(std::move(data));
    if (!good) stream.setstate(std::ios::failbit);
    return stream;
}

ModFileWriter::ModFileWriter(const std::filesystem::path& path, bool encrypted, uint64_t size) : stream_(path, std::ios::binary), encrypted_(encrypted) {
    if (!encrypted) return;
    std::array<uint8_t, 8> nonce;
    std::random_device random;
    for (uint8_t& byte : nonce) byte = uint8_t(random());
    if (!key) {
        stream_.setstate(std::ios::failbit);
        return;
    }
    cipher_ = Cipher(*key, nonce);
    stream_ << kUnpacked;
    stream_.write(reinterpret_cast<const char*>(nonce.data()), 8);
    for (int i = 0; i < 8; ++i) stream_.put(char(size >> 8 * i));
}

bool ModFileWriter::write(const void* data, size_t count) {
    if (!encrypted_) return bool(stream_.write(static_cast<const char*>(data), std::streamsize(count)));
    std::vector<uint8_t> copy(static_cast<const uint8_t*>(data), static_cast<const uint8_t*>(data) + count);
    cipher_.apply(copy.data(), count, done_);
    done_ += count;
    return bool(stream_.write(reinterpret_cast<const char*>(copy.data()), std::streamsize(count)));
}

bool ModFileWriter::close() {
    stream_.close();
    return bool(stream_);
}

}  // namespace rb2::modloader
