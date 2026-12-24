#include "ps3_files.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <optional>
#include <stdexcept>

#include "mod_file.h"
#include "paths.h"
#include "ps3_convert.h"

namespace rb2::modloader {
namespace {

namespace fs = std::filesystem;

constexpr std::string_view converter_version = "ps3-character-vram-v14 rb2-port-2";  // the cache is shared with the original, which places the small sizes of textures wrongly

std::string_view magic(const Bytes& data) { return data.size() < 4 ? std::string_view() : std::string_view(reinterpret_cast<const char*>(data.data()), 4); }

bool is_supported(const Texture& texture) {
    if (texture.format != 0 && !is_block_format(texture.format)) return false;
    uint64_t size = 0;
    uint32_t width = texture.width, height = texture.height;
    for (int mip = 0; mip < std::max<int>(texture.mips, 1); ++mip, width = half(width), height = half(height)) {
        if (texture.format == 0) size += uint64_t(width) * height * 4;
        else size += uint64_t(std::max((width + 3) / 4, 1u)) * std::max((height + 3) / 4, 1u) * (texture.format == 8 || texture.format == 15 ? 8 : 16);
    }
    return size == texture.size;
}

template <typename Packed>
auto find_part(Packed& packed, const char* ending) {
    const auto part = std::ranges::find_if(packed.parts, [&](const PackedFile::Part& p) { return lower(p.name).ends_with(ending); });
    return part == packed.parts.end() ? nullptr : &*part;
}

enum class Kind { Unknown, Xbox, Ps3 };

// Ps3: the _s file is surely from the PS3. Unknown: it may be, or it cannot be read.
Kind inspect_structure(const fs::path& file) try {
    const PackedFile packed = read_packed_file(file);
    const PackedFile::Part* part = find_part(packed, ".spr");
    if (!part) return Kind::Unknown;
    if (magic(part->data) == "SPR3") return Kind::Xbox;
    if (magic(part->data) != "SPRP") return Kind::Unknown;
    const std::vector<Texture> textures = read_textures(part->data);
    const auto is_unaligned = [](const Texture& texture) { return texture.offset % 0x1000 != 0; };
    return std::ranges::all_of(textures, is_supported) && std::ranges::any_of(textures, is_unaligned) ? Kind::Ps3 : Kind::Unknown;
} catch (const std::runtime_error&) {
    return Kind::Unknown;
}

// NAME_i.zpak -> NAME_s.zpak; nothing if the file is not one of the three.
std::optional<fs::path> sibling(const fs::path& file, char letter) {
    std::string name = utf8(file.filename());
    const std::string small = lower(name);
    const size_t dot = small.ends_with(".zpak") ? small.size() - 5 : small.ends_with(".pak") ? small.size() - 4 : 0;
    if (dot < 2 || small[dot - 2] != '_' || std::string_view("isv").find(small[dot - 1]) == std::string_view::npos) return {};
    name[dot - 1] = std::isupper(static_cast<unsigned char>(name[dot - 1])) ? char(std::toupper(letter)) : letter;  // Linux tells capitals apart
    return file.parent_path() / from_utf8(name);
}

void convert(const fs::path& structure, const fs::path& pixels, const fs::path& cache) {
    if (is_converted({structure, pixels}, cache, converter_version)) return;
    PackedFile packed_structure = read_packed_file(structure), packed_pixels = read_packed_file(pixels);
    PackedFile::Part* spr = find_part(packed_structure, ".spr");
    PackedFile::Part* vram = find_part(packed_pixels, ".vram");
    if (!spr || !vram) throw std::runtime_error("PS3 character triplet is missing SPR or VRAM payload");
    convert_ps3_textures(spr->data, vram->data, TextureUse::Character);
    packed_pixels.alignment = 0x1000;
    std::error_code error;
    fs::create_directories(cache, error);
    write_cache_file(cache / structure.filename(), pack(packed_structure), ModFile(structure).encrypted());
    write_cache_file(cache / pixels.filename(), pack(packed_pixels), ModFile(pixels).encrypted());
    write_cache_file(cache / "adapter.version", Bytes(converter_version.begin(), converter_version.end()));
}

}  // namespace

bool is_block_format(uint8_t format) {
    constexpr uint8_t formats[] = {8, 15, 24, 31, 32, 39};
    return std::ranges::find(formats, format) != std::end(formats);
}

uint32_t half(uint32_t size) { return std::max(size >> 1, 1u); }

void check_structure(const Bytes& data) {
    const std::string_view start = magic(data);
    if (data.size() < 0x40 || (start != "SPRP" && start != "SPR3" && start != std::string_view("SPR\0", 4))) throw std::runtime_error("PS3 character structure does not contain SPRP");
}

SprEntries::SprEntries(const Bytes& data) {
    const auto fail = [](const char* message) { throw std::runtime_error(message); };
    if (data.size() < 0x40) fail("invalid SPR layout");
    const size_t types = read_u32(data, 8), names = 0x40 + size_t(read_u32(data, 0x14)), entries = names + read_u32(data, 0x18);
    descriptions = entries + read_u32(data, 0x1c);
    if (descriptions > data.size() || types > (names - 0x40) / 12) fail("invalid SPR layout");
    size_t entry = entries;
    for (size_t type = 0x40; type < 0x40 + types * 12; type += 12) {
        const size_t count = read_u32(data, type + 8);
        if (count > (descriptions - entry) / 32) fail("the entries exceed their SPR declaration");
        for (size_t i = 0; i < count; ++i, entry += 32) {
            SprEntry found{{data.begin() + ptrdiff_t(type), data.begin() + ptrdiff_t(type + 4)}, {}, descriptions + read_u32(data, entry + 12), read_u32(data, entry + 16)};
            if (found.size && (found.at > data.size() || found.size > data.size() - found.at)) fail("an entry points outside the SPR");
            for (size_t c = names + read_u32(data, entry + 8); c < entries && data[c]; ++c) found.name += char(data[c]);
            list.push_back(std::move(found));
        }
    }
}

std::vector<Texture> read_textures(const Bytes& data) {
    check_structure(data);
    // Header, list of types, names, list of entries, descriptions.
    const size_t types = read_u32(data, 8), names = 0x40 + size_t(read_u32(data, 0x14)), names_size = read_u32(data, 0x18);
    const size_t entries = names + names_size, descriptions = entries + read_u32(data, 0x1c);
    if (types > (data.size() - 0x40) / 12 || descriptions > data.size()) throw std::runtime_error("invalid SPRP table layout");

    size_t entry = entries;
    for (size_t type = 0x40; type < 0x40 + types * 12; type += 12) {
        const size_t count = read_u32(data, type + 8);
        if (!std::equal(data.begin() + ptrdiff_t(type), data.begin() + ptrdiff_t(type + 4), "TX2D")) {
            entry += count * 32;
            continue;
        }
        std::vector<Texture> textures;
        for (size_t i = 0; i < count; ++i, entry += 32) {
            if (entry > data.size() || data.size() - entry < 32) throw std::runtime_error("truncated TX2D entry table");
            const size_t at = descriptions + read_u32(data, entry + 12), name = read_u32(data, entry + 8);
            if (at > data.size() || data.size() - at < 0x24) throw std::runtime_error("TX2D descriptor points outside SPRP");
            Texture texture{at, {}, read_u32(data, at), read_u32(data, at + 4), read_u32(data, at + 12), read_u16(data, at + 16), read_u16(data, at + 18), read_u16(data, at + 22), data[at + 32]};
            if (name < names_size)
                for (size_t c = names + name; c < data.size() && data[c]; ++c) texture.name += char(data[c]);
            textures.push_back(std::move(texture));
        }
        return textures;
    }
    throw std::runtime_error("SPRP contains no TX2D descriptors");
}

void write_cache_file(const fs::path& file, const Bytes& data, bool encrypted) {
    // Under another name first, so that an interrupted conversion never leaves half a file.
    fs::path temporary = file;
    temporary += ".tmp";
    ModFileWriter stream(temporary, encrypted, data.size());
    const bool written = stream.write(data.data(), data.size()) && stream.close();
    std::error_code error;
    if (written) fs::rename(temporary, file, error);
    if (!written || error) throw std::runtime_error("could not write PS3 compatibility cache file");
}

bool is_converted(std::initializer_list<fs::path> files, const fs::path& cache, std::string_view version) {
    std::ifstream stream(cache / "adapter.version", std::ios::binary);
    if (std::string(std::istreambuf_iterator<char>(stream), {}) != version) return false;
    auto source = fs::file_time_type::min(), made = fs::file_time_type::max();
    for (const fs::path& file : files) {
        std::error_code e1, e2;
        source = std::max(source, fs::last_write_time(file, e1));
        made = std::min(made, fs::last_write_time(cache / file.filename(), e2));
        if (e1 || e2) return false;
    }
    return source <= made;
}

AcceptedPs3File accept_ps3_file(const fs::path& file, const fs::path& cache) {
    const auto structure = sibling(file, 's'), pixels = sibling(file, 'v');
    if (!structure) throw std::runtime_error("PS3 character asset is not an i/s/v triplet");
    const Kind kind = inspect_structure(*structure);
    if (kind == Kind::Xbox) return {"native_xbox_in_ps3_mod", file};
    // The original left the textures of these to its own graphics code and converted only the rest.
    const bool direct = kind == Kind::Ps3;
    if (sibling(file, 'i')->filename() == file.filename()) return {direct ? "native_ps3_direct" : "native_ps3_ioram", file};
    if (!is_file(*structure) || !is_file(*pixels)) throw std::runtime_error("PS3 character triplet is incomplete");
    convert(*structure, *pixels, cache);
    return {direct ? "native_ps3_direct" : "native_ps3_vram", cache / file.filename()};
}

}  // namespace rb2::modloader
