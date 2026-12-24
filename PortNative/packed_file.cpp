#include "packed_file.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <stdexcept>

namespace rb2::modloader {
namespace {

bool has_text(const Bytes& data, size_t at, std::string_view text) {
    return at <= data.size() && data.size() - at >= text.size() && std::equal(text.begin(), text.end(), data.begin() + ptrdiff_t(at));
}

[[noreturn]] void fail(const char* message) { throw std::runtime_error(message); }

// One block: a byte with an even value is followed by value/2 plain bytes; an odd one repeats value/2 bytes from further back.
void unpack_block(const Bytes& data, size_t at, size_t end, size_t declared, Bytes& out) {
    const size_t start = out.size();
    while (at < end) {
        const uint8_t token = data[at++];
        const size_t count = token >> 1;
        if (token & 1) {
            if (at >= end) fail("truncated STPZ back-reference");
            const size_t distance = data[at++];
            if (distance == 0 || distance > out.size() - start) fail("invalid STPZ back-reference");
            for (size_t i = 0; i < count; ++i) out.push_back(out[out.size() - distance]);
        } else {
            if (count > end - at) fail("truncated STPZ literal");
            out.insert(out.end(), data.begin() + ptrdiff_t(at), data.begin() + ptrdiff_t(at + count));
            at += count;
        }
        if (out.size() - start > declared) fail("STPZ block expands beyond declared size");
    }
    if (out.size() - start != declared) fail("STPZ block size does not match its declaration");
}

Bytes unpack(const Bytes& data) {
    if (data.size() < 0x20) fail("asset is neither STPZ nor STPK");
    const auto little = [&](size_t at) { return __builtin_bswap32(read_u32(data, at)); };
    size_t total = 0;
    if (has_text(data, 0x10, "SCD0")) total = read_u32(data, 0x14);
    else if (has_text(data, 0x10, "0DCS")) total = little(0x14);
    else fail("unsupported STPZ entry");

    Bytes out;
    for (size_t at = 0x20; out.size() < total;) {
        if (data.size() < at || data.size() - at < 0x10) fail("truncated STPZ sub-entry");
        const bool big = has_text(data, at, "SCL0");
        if (!big && !has_text(data, at, "0LCS")) fail("unsupported STPZ compression block");
        const size_t declared = big ? read_u32(data, at + 4) : little(at + 4), size = big ? read_u32(data, at + 8) : little(at + 8);
        if (size < 0x10 || size > data.size() - at) fail("invalid STPZ compression block size");
        const size_t before = out.size();
        unpack_block(data, at + 0x10, at + size, declared, out);
        if (declared > total - before) fail("STPZ output exceeds declared size");
        at += size;
    }
    return out;
}

}  // namespace

uint32_t read_u32(const Bytes& data, size_t at) {
    if (at > data.size() || data.size() - at < 4) return 0;
    return uint32_t(data[at]) << 24 | uint32_t(data[at + 1]) << 16 | uint32_t(data[at + 2]) << 8 | data[at + 3];
}

uint16_t read_u16(const Bytes& data, size_t at) {
    if (at > data.size() || data.size() - at < 2) return 0;
    return uint16_t(data[at] << 8 | data[at + 1]);
}

void write_u32(Bytes& data, size_t at, uint32_t value) {
    for (int i = 0; i < 4; ++i) data[at + size_t(i)] = uint8_t(value >> (24 - i * 8));
}

Bytes pack(const PackedFile& packed) {
    const uint32_t alignment = packed.alignment;
    const auto align = [](size_t size, size_t to) { return (size + to - 1) & ~(to - 1); };
    const size_t step = alignment == 0x80 || alignment == 0x800 || alignment == 0x1000 ? alignment : 0x10;
    Bytes out(align(0x10 + packed.parts.size() * 0x30, step));
    std::copy_n("STPK", 4, out.begin());
    write_u32(out, 4, packed.version);
    write_u32(out, 8, uint32_t(packed.parts.size()));
    write_u32(out, 12, alignment);
    size_t entry = 0x10;
    for (const PackedFile::Part& part : packed.parts) {
        write_u32(out, entry, uint32_t(out.size()));
        write_u32(out, entry + 4, uint32_t(part.data.size()));
        write_u32(out, entry + 8, part.extra[0]);
        write_u32(out, entry + 12, part.extra[1]);
        std::copy_n(part.name.begin(), std::min<size_t>(part.name.size(), 0x20), out.begin() + ptrdiff_t(entry + 0x10));
        out.insert(out.end(), part.data.begin(), part.data.end());
        out.resize(align(out.size(), step));
        entry += 0x30;
    }
    if (alignment >= 0x80 && (alignment & (alignment - 1)) == 0) out.resize(align(out.size(), alignment));
    return out;
}

PackedFile read_packed_file(const std::filesystem::path& file) {
    std::ifstream stream(file, std::ios::binary);
    if (!stream) fail("could not open PS3 asset");
    Bytes data{std::istreambuf_iterator<char>(stream), {}};
    if (stream.bad()) fail("could not read PS3 asset");
    return read_packed_data(data);
}

uint64_t unpacked_size(const std::filesystem::path& file) {
    Bytes start(0x18);
    std::ifstream(file, std::ios::binary).read(reinterpret_cast<char*>(start.data()), std::streamsize(start.size()));
    std::error_code error;
    if (has_text(start, 0, "STPK")) return std::filesystem::file_size(file, error);
    if (!has_text(start, 0, "STPZ")) return 0;
    const uint32_t size = read_u32(start, 0x14);
    return has_text(start, 0x10, "0DCS") ? __builtin_bswap32(size) : size;
}

PackedFile read_packed_data(const Bytes& data) {
    if (has_text(data, 0, "STPZ")) return read_nested_file(unpack(data));
    if (!has_text(data, 0, "STPK")) fail("asset is neither STPZ nor STPK");
    return read_nested_file(data);
}

PackedFile read_nested_file(const Bytes& data) {
    if (!has_text(data, 0, "STPK") || data.size() < 0x10) fail("decompressed asset is not STPK");

    PackedFile packed{read_u32(data, 4), read_u32(data, 12), {}};
    const uint32_t count = read_u32(data, 8);
    if (count > (data.size() - 0x10) / 0x30) fail("invalid STPK entry count");
    for (size_t entry = 0x10; entry < 0x10 + size_t(count) * 0x30; entry += 0x30) {
        const size_t offset = read_u32(data, entry), size = read_u32(data, entry + 4);
        if (offset > data.size() || size > data.size() - offset) fail("STPK entry points outside the package");
        PackedFile::Part part{{read_u32(data, entry + 8), read_u32(data, entry + 12)}, {}, {}};
        for (size_t i = entry + 0x10; i < entry + 0x30 && data[i]; ++i) part.name += char(data[i]);
        part.data.assign(data.begin() + ptrdiff_t(offset), data.begin() + ptrdiff_t(offset + size));
        packed.parts.push_back(std::move(part));
    }
    return packed;
}

}  // namespace rb2::modloader
