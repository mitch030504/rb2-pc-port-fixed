#include "zip.h"

#include <algorithm>
#include <array>
#include <stdexcept>

namespace rb2::zip {
namespace {

namespace fs = std::filesystem;
using Error = std::runtime_error;

uint64_t number(std::string_view data, size_t at, int bytes) {
    uint64_t value = 0;
    for (int i = 0; i < bytes; i++) value |= uint64_t(uint8_t(data[at + i])) << (8 * i);
    return value;
}

class Inflater {
public:
    Inflater(std::string_view in, uint64_t size) : in_(in), size_(size) {}

    std::string run() {
        bool last;
        do {
            last = bits(1);
            switch (bits(2)) {
                case 0: stored(); break;
                case 1: fixed(); break;
                case 2: dynamic(); break;
                default: throw Error("invalid block type");
            }
        } while (!last);
        if (out_.size() != size_) 
            throw Error("Deflate stream gave " + std::to_string(out_.size()) + " bytes, the entry says " + std::to_string(size_));
        return std::move(out_);
    }

private:
    // Canonical Huffman code: how many symbols each length has, and the symbols in code order.
    struct Code {
        std::array<uint16_t, 16> count{};
        std::vector<uint16_t> symbols;

        bool build(const uint8_t* lengths, size_t n) {  // false when there are too many codes
            for (size_t i = 0; i < n; i++) count[lengths[i]]++;
            count[0] = 0;
            int left = 1;
            for (int length = 1; length < 16; length++)
                if ((left = left * 2 - count[length]) < 0) return false;
            std::array<uint16_t, 17> start{};
            for (int length = 1; length < 16; length++) start[length + 1] = start[length] + count[length];
            symbols.resize(start[16]);
            for (size_t i = 0; i < n; i++)
                if (lengths[i]) symbols[start[lengths[i]]++] = uint16_t(i);
            return true;
        }
    };

    uint32_t bits(int n) {
        while (have_ < n) {
            if (at_ == in_.size()) throw Error("Deflate stream ends early");
            hold_ |= uint32_t(uint8_t(in_[at_++])) << have_;
            have_ += 8;
        }
        uint32_t value = hold_ & ((1u << n) - 1);
        hold_ >>= n;
        have_ -= n;
        return value;
    }

    int symbol(const Code& code) {  // -1: no such code, or no data left
        int value = 0, first = 0, index = 0;
        for (int length = 1; length < 16; length++) {
            if (have_ == 0 && at_ == in_.size()) return -1;
            value |= int(bits(1));
            int count = code.count[length];
            if (value - first < count) return code.symbols[index + value - first];
            index += count;
            first = (first + count) * 2;
            value *= 2;
        }
        return -1;
    }

    void stored() {
        hold_ = 0;
        have_ = 0;
        if (in_.size() - at_ < 4) throw Error("stored block ends early");
        uint64_t length = number(in_, at_, 2);
        if (length != (~number(in_, at_ + 2, 2) & 0xffff)) throw Error("stored block length check failed");
        at_ += 4;
        if (in_.size() - at_ < length) throw Error("stored block ends early");
        if (size_ - out_.size() < length) throw Error("more data than the entry size");
        out_.append(in_, at_, length);
        at_ += length;
    }

    void fixed() {
        uint8_t lengths[288 + 30];
        std::fill_n(lengths, 144, 8);
        std::fill_n(lengths + 144, 112, 9);
        std::fill_n(lengths + 256, 24, 7);
        std::fill_n(lengths + 280, 8, 8);
        std::fill_n(lengths + 288, 30, 5);
        Code literals, distances;
        literals.build(lengths, 288);
        distances.build(lengths + 288, 30);
        block(literals, distances);
    }

    void dynamic() {
        static constexpr uint8_t kOrder[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
        size_t literal_count = bits(5) + 257, distance_count = bits(5) + 1, code_count = bits(4) + 4;
        if (literal_count > 286 || distance_count > 30) throw Error("too many length or distance codes");
        uint8_t lengths[320] = {};
        for (size_t i = 0; i < code_count; i++) lengths[kOrder[i]] = uint8_t(bits(3));
        Code code_lengths;
        if (!code_lengths.build(lengths, 19)) throw Error("bad code-length code");
        std::fill_n(lengths, 19, 0);
        for (size_t i = 0; i < literal_count + distance_count;) {
            int s = symbol(code_lengths);
            if (s < 0) throw Error("bad code-length symbol");
            if (s < 16) {
                lengths[i++] = uint8_t(s);
                continue;
            }
            if (s == 16 && i == 0) throw Error("bad code-length symbol");
            uint8_t value = s == 16 ? lengths[i - 1] : 0;
            size_t repeat = s == 16 ? 3 + bits(2) : s == 17 ? 3 + bits(3) : 11 + bits(7);
            if (i + repeat > literal_count + distance_count) throw Error("too many code lengths");
            while (repeat--) lengths[i++] = value;
        }
        Code literals, distances;
        if (!literals.build(lengths, literal_count) || !distances.build(lengths + literal_count, distance_count))
            throw Error("bad literal or distance code");
        block(literals, distances);
    }

    void block(const Code& literals, const Code& distances) {
        static constexpr uint16_t kLength[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
                                                 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
        static constexpr uint8_t kLengthBits[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                                    2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
        static constexpr uint16_t kDistance[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129,
                                                   193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097,
                                                   6145, 8193, 12289, 16385, 24577};
        for (;;) {
            int s = symbol(literals);
            if (s < 0) throw Error("bad literal/length code");
            if (s == 256) return;
            if (s < 256) {
                if (out_.size() == size_) throw Error("more data than the entry size");
                out_.push_back(char(s));
                continue;
            }
            if (s > 285) throw Error("bad length symbol");
            size_t length = kLength[s - 257] + bits(kLengthBits[s - 257]);
            int d = symbol(distances);
            if (d < 0 || d > 29) throw Error("bad distance code");
            size_t distance = kDistance[d] + bits(d < 4 ? 0 : d / 2 - 1);
            if (distance > out_.size()) throw Error("distance before the start of the data");
            if (out_.size() + length > size_) throw Error("more data than the entry size");
            for (size_t from = out_.size() - distance; length--; from++) out_.push_back(out_[from]);
        }
    }

    std::string_view in_;
    uint64_t size_;
    std::string out_;
    size_t at_ = 0;
    uint32_t hold_ = 0;
    int have_ = 0;
};

bool is_reserved(std::string_view part) {  // the names of Windows devices, with any extension
    std::string stem(part.substr(0, part.find('.')));
    for (char& c : stem) c = c >= 'a' && c <= 'z' ? char(c - 32) : c;
    if (stem.size() == 4) return (stem.starts_with("COM") || stem.starts_with("LPT")) && stem[3] >= '0' && stem[3] <= '9';
    return stem == "CON" || stem == "PRN" || stem == "AUX" || stem == "NUL";
}

bool is_utf8(std::string_view text) {
    for (size_t i = 0; i < text.size();) {
        uint8_t c = uint8_t(text[i++]);
        int more = c < 0x80 ? 0 : c >= 0xc2 && c < 0xe0 ? 1 : c >= 0xe0 && c < 0xf0 ? 2 : c >= 0xf0 && c < 0xf5 ? 3 : -1;
        if (more < 0 || text.size() - i < size_t(more)) return false;
        uint32_t code = c & (0x3f >> more);
        for (int k = 0; k < more; k++, i++) {
            if ((uint8_t(text[i]) & 0xc0) != 0x80) return false;
            code = code << 6 | (uint8_t(text[i]) & 0x3f);
        }
        if ((more == 2 && (code < 0x800 || (code >= 0xd800 && code < 0xe000))) || (more == 3 && (code < 0x10000 || code > 0x10ffff)))
            return false;
    }
    return true;
}

}  // namespace

uint32_t crc32(std::string_view data, uint32_t crc) {
    static const auto table = [] {
        std::array<uint32_t, 256> t;
        for (uint32_t i = 0; i < 256; i++) {
            t[i] = i;
            for (int k = 0; k < 8; k++) t[i] = t[i] >> 1 ^ (t[i] & 1 ? 0xedb88320 : 0);
        }
        return t;
    }();
    crc = ~crc;
    for (char c : data) crc = table[(crc ^ uint8_t(c)) & 0xff] ^ crc >> 8;
    return ~crc;
}

std::string inflate(std::string_view data, uint64_t size) { return Inflater(data, size).run(); }

std::optional<fs::path> safe_path(std::string_view name) {
    if (name.empty() || name.size() > 1024 || name[0] == '/' || !is_utf8(name)) return std::nullopt;
    if (name.back() == '/') name.remove_suffix(1);
    fs::path path;
    for (size_t at = 0; at <= name.size();) {
        size_t end = std::min(name.find('/', at), name.size());
        std::string_view part = name.substr(at, end - at);
        if (part.empty() || part.back() == ' ' || part.back() == '.' || is_reserved(part)) return std::nullopt;
        for (char c : part)
            if (uint8_t(c) < 0x20 || std::string_view("\"*:<>?\\|").find(c) != std::string_view::npos) return std::nullopt;
        path /= fs::path(std::u8string(part.begin(), part.end()));
        at = end + 1;
    }
    return path;
}

Archive::Archive(const fs::path& path) {
    std::error_code error;
    file_size_ = fs::file_size(path, error);
    if (error) throw Error("could not read the file size");
    file_.open(path, std::ios::binary);
    if (!file_) throw Error("could not open the file");
    read_directory();
}

const Entry* Archive::find(std::string_view name) const {
    auto it = std::ranges::find(entries_, name, &Entry::name);
    return it == entries_.end() ? nullptr : &*it;
}

std::string Archive::bytes(uint64_t offset, uint64_t size, const char* error) {
    std::string data(size, '\0');
    file_.clear();
    file_.seekg(std::streamoff(offset));
    if (!file_.read(data.data(), std::streamsize(size))) throw Error(error);
    return data;
}

void Archive::read_directory() {
    constexpr size_t kEnd = 22, kZip64Locator = 20, kZip64End = 56, kEntry = 46;
    if (file_size_ < kEnd) throw Error("not a ZIP file (too small)");
    // The end record, its longest comment and the ZIP64 locator before it.
    size_t tail_size = size_t(std::min<uint64_t>(file_size_, kEnd + 0xffff + kZip64Locator));
    std::string tail = bytes(file_size_ - tail_size, tail_size, "could not read the end of the file");
    size_t end = tail_size - kEnd;
    while (number(tail, end, 4) != 0x06054b50 || end + kEnd + number(tail, end + 20, 2) != tail_size)
        if (end-- == 0) throw Error("not a ZIP file (no central directory)");

    uint64_t disk = number(tail, end + 4, 2) | number(tail, end + 6, 2);
    uint64_t count = number(tail, end + 10, 2), size = number(tail, end + 12, 4), start = number(tail, end + 16, 4);
    if (count == 0xffff || size == 0xffffffff || start == 0xffffffff) {
        if (end < kZip64Locator || number(tail, end - kZip64Locator, 4) != 0x07064b50) throw Error("ZIP64 locator is missing");
        constexpr const char* kBroken = "ZIP64 end of central directory is broken";
        uint64_t at = number(tail, end - kZip64Locator + 8, 8);
        if (file_size_ < kZip64End || at > file_size_ - kZip64End) throw Error(kBroken);
        std::string record = bytes(at, kZip64End, kBroken);
        if (number(record, 0, 4) != 0x06064b50) throw Error(kBroken);
        disk = number(record, 16, 4) | number(record, 20, 4);
        count = number(record, 32, 8);
        size = number(record, 40, 8);
        start = number(record, 48, 8);
    }
    if (disk) throw Error("multi-disk ZIP files are not supported");
    if (size > 0x10000000 || count > 1000000 || start > file_size_ || size > file_size_ - start)
        throw Error("central directory is out of range");

    std::string directory = bytes(start, size, "could not read the central directory");
    for (uint64_t i = 0, at = 0; i < count; i++) {
        auto broken = [&] { return Error("central directory entry " + std::to_string(i) + " is broken"); };
        if (directory.size() - at < kEntry || number(directory, at, 4) != 0x02014b50) throw broken();
        size_t name = number(directory, at + 28, 2), extra = number(directory, at + 30, 2), comment = number(directory, at + 32, 2);
        if (directory.size() - at - kEntry < name + extra + comment) throw broken();
        Entry entry;
        entry.name = directory.substr(at + kEntry, name);
        entry.flags = uint16_t(number(directory, at + 8, 2));
        entry.method = uint16_t(number(directory, at + 10, 2));
        entry.crc = uint32_t(number(directory, at + 16, 4));
        entry.packed_size = number(directory, at + 20, 4);
        entry.size = number(directory, at + 24, 4);
        entry.header_offset = number(directory, at + 42, 4);
        entry.is_directory = entry.name.ends_with('/');
        uint64_t entry_disk = number(directory, at + 34, 2);
        // ZIP64 extra field: only the values that did not fit, in this order.
        for (size_t p = at + kEntry + name, stop = p + extra; p + 4 <= stop;) {
            size_t field_end = p + 4 + number(directory, p + 2, 2);
            if (field_end > stop) break;
            if (number(directory, p, 2) == 1) {
                size_t q = p + 4;
                auto take = [&](uint64_t& value, uint64_t missing, int width) {
                    if (value != missing || q + width > field_end) return;
                    value = number(directory, q, width);
                    q += width;
                };
                take(entry.size, 0xffffffff, 8);
                take(entry.packed_size, 0xffffffff, 8);
                take(entry.header_offset, 0xffffffff, 8);
                take(entry_disk, 0xffff, 4);
            }
            p = field_end;
        }
        if (entry_disk) throw Error("multi-disk ZIP files are not supported");
        entries_.push_back(std::move(entry));
        at += kEntry + name + extra + comment;
    }
}

uint64_t Archive::data_offset(const Entry& entry) {
    constexpr size_t kHeader = 30;
    if (entry.flags & 1) throw Error("entry is encrypted");
    if (entry.method == 0 && entry.packed_size != entry.size) throw Error("stored entry sizes differ");
    if (entry.method != 0 && entry.method != 8) throw Error("compression method " + std::to_string(entry.method) + " is not supported");
    constexpr const char* kBroken = "local header is broken";
    if (entry.header_offset > file_size_) throw Error(kBroken);
    std::string header = bytes(entry.header_offset, kHeader, kBroken);
    if (number(header, 0, 4) != 0x04034b50) throw Error(kBroken);
    uint64_t start = entry.header_offset + kHeader + number(header, 26, 2) + number(header, 28, 2);
    if (start > file_size_ || entry.packed_size > file_size_ - start) throw Error("entry data is out of range");
    return start;
}

std::string Archive::read(const Entry& entry) {
    uint64_t start = data_offset(entry);
    if (entry.size > 0x40000000 || entry.packed_size > 0x40000000) throw Error("entry is too large");
    std::string data = bytes(start, entry.packed_size, "could not read the entry data");
    if (entry.method == 8) data = inflate(data, entry.size);
    if (crc32(data) != entry.crc) throw Error("CRC32 check failed");
    return data;
}

void Archive::extract(const Entry& entry, const fs::path& target) {
    // Stored entries can be larger than memory, so they are copied in pieces.
    uint64_t start = entry.method == 0 ? data_offset(entry) : 0;
    std::string piece = entry.method == 0 ? std::string() : read(entry);
    std::ofstream out(target, std::ios::binary);
    if (!out) throw Error(entry.method == 0 ? "could not create the file" : "could not write the file");
    try {
        uint32_t crc = 0;
        for (uint64_t done = 0; entry.method == 0 && done < entry.size; done += piece.size()) {
            piece = bytes(start + done, std::min<uint64_t>(entry.size - done, 1 << 20), "could not read the entry data");
            crc = crc32(piece, crc);
            if (!out.write(piece.data(), std::streamsize(piece.size()))) throw Error("could not write the file");
        }
        if (entry.method == 0 && crc != entry.crc) throw Error("CRC32 check failed");
        if (entry.method != 0) out.write(piece.data(), std::streamsize(piece.size()));
        out.close();
        if (!out) throw Error("could not write the file");
    } catch (...) {
        out.close();
        std::error_code ignored;
        fs::remove(target, ignored);
        throw;
    }
}

}  // namespace rb2::zip
