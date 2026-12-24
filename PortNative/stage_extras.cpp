#include "stage_extras.h"

#include <algorithm>
#include <array>
#include <bit>
#include <map>
#include <set>
#include <charconv>
#include <iterator>
#include <stdexcept>

#include "mod_file.h"
#include "paths.h"
#include "png.h"
#include "ps3_convert.h"
#include "ps3_files.h"

namespace rb2::modloader {
namespace {

namespace fs = std::filesystem;

constexpr uint8_t kNoAlpha = 8, kAlpha = 24, kNormalMap = 32;  // DXT1, DXT5 and two channels
constexpr uint32_t kHasAlpha = 0x20;                           // in a texture's flags

// The name without the ending of a picture, which both the game's names and those of the files may have.
std::string stem_of(const std::string& name) {
    const std::string small = lower(name);
    for (const char* end : {".png", ".dds", ".tga", ".bmp", ".jpg"})
        if (small.ends_with(end)) return name.substr(0, name.size() - 4);
    return name;
}

// Pictures are alpha, red, green, blue. The next smaller size:
Bytes smaller(const Bytes& from, uint32_t width, uint32_t height) {
    const uint32_t across = half(width), down = half(height);
    Bytes to(size_t(across) * down * 4);
    for (uint32_t y = 0; y < down; ++y)
        for (uint32_t x = 0; x < across; ++x)
            for (uint32_t c = 0; c < 4; ++c) {
                uint32_t sum = 0;
                for (uint32_t i = 0; i < 4; ++i) sum += from[(size_t(std::min(y * 2 + i / 2, height - 1)) * width + std::min(x * 2 + i % 2, width - 1)) * 4 + c];
                to[(size_t(y) * across + x) * 4 + c] = uint8_t((sum + 2) / 4);
            }
    return to;
}

using Block = std::array<std::array<uint8_t, 4>, 16>;  // 4 by 4 pixels

// Two colours of 16 bits, and for each pixel the nearest of four on the line between them.
void put_colours(Bytes& out, const Block& pixels) {
    int low[3] = {255, 255, 255}, high[3]{}, sum[3]{}, main = 0;
    for (const auto& pixel : pixels)
        for (int c = 0; c < 3; ++c) low[c] = std::min<int>(low[c], pixel[c + 1]), high[c] = std::max<int>(high[c], pixel[c + 1]), sum[c] += pixel[c + 1];
    for (int c = 1; c < 3; ++c)
        if (high[c] - low[c] > high[main] - low[main]) main = c;
    for (int c = 0; c < 3; ++c) {  // a colour that falls while the strongest one rises
        int together = 0;
        for (const auto& pixel : pixels) together += (pixel[c + 1] * 16 - sum[c]) * (pixel[main + 1] * 16 - sum[main]) / 16;
        if (together < 0) std::swap(low[c], high[c]);
    }
    const auto short_of = [](const int (&color)[3]) { return uint32_t((color[0] * 31 + 127) / 255 << 11 | (color[1] * 63 + 127) / 255 << 5 | (color[2] * 31 + 127) / 255); };
    uint32_t first = short_of(high), second = short_of(low);
    if (first < second) std::swap(first, second);  // the other way round there would be only three colours
    int palette[4][3];
    for (int c = 0; c < 3; ++c) {
        const int shift = c == 0 ? 11 : c == 1 ? 5 : 0, most = c == 1 ? 63 : 31;
        const int a = int(first >> shift & uint32_t(most)) * 255 / most, b = int(second >> shift & uint32_t(most)) * 255 / most;
        palette[0][c] = a, palette[1][c] = b, palette[2][c] = (a * 2 + b) / 3, palette[3][c] = (a + b * 2) / 3;
    }
    uint32_t chosen = 0;
    for (uint32_t i = 0; first != second && i < 16; ++i) {
        const auto away = [&](const int (&color)[3]) {
            int all = 0;
            for (int c = 0; c < 3; ++c) all += (color[c] - pixels[i][c + 1]) * (color[c] - pixels[i][c + 1]);
            return all;
        };
        chosen |= uint32_t(std::ranges::min_element(palette, {}, away) - palette) << i * 2;
    }
    for (const uint32_t word : {first | second << 16, chosen})
        for (int i = 0; i < 4; ++i) out.push_back(uint8_t(word >> i * 8));
}

// The largest and the smallest value, and for each pixel which of eight between them.
void put_values(Bytes& out, const Block& pixels, uint32_t channel) {
    int low = 255, high = 0;
    for (const auto& pixel : pixels) low = std::min<int>(low, pixel[channel]), high = std::max<int>(high, pixel[channel]);
    uint64_t packed = uint64_t(high) | uint64_t(low) << 8;
    for (int i = 0; high > low && i < 16; ++i) {
        const int step = ((high - pixels[size_t(i)][channel]) * 7 + (high - low) / 2) / (high - low);  // 0 is the largest, 7 the smallest
        packed |= uint64_t(step == 0 ? 0 : step == 7 ? 1 : step + 1) << (16 + i * 3);
    }
    for (int i = 0; i < 8; ++i) out.push_back(uint8_t(packed >> i * 8));
}

// Fills in size and format of the texture; returns its pixels in all sizes, as add_texture takes them.
Bytes compress(const fs::path& file, Texture& texture, uint32_t most) {
    const auto [wide, high] = png_size(file);
    const auto side = [&](uint32_t size) { return std::clamp(std::bit_floor(size + size / 2), 16u, most); };
    uint32_t width = side(wide), height = side(high);
    Bytes picture = read_png(file, width, height), out;
    bool clear = false;
    for (size_t i = 0; i < picture.size(); i += 4) clear |= picture[i] < 255;
    if (texture.format != kNormalMap) texture.format = clear || (texture.format != kNoAlpha && texture.flags & kHasAlpha) ? kAlpha : kNoAlpha;
    if (texture.format == kAlpha) texture.flags |= kHasAlpha;
    texture.width = uint16_t(width), texture.height = uint16_t(height), texture.mips = uint16_t(std::bit_width(std::max(width, height)));
    for (uint32_t size = 0; size < texture.mips; ++size, width = half(width), height = half(height)) {
        for (uint32_t top = 0; top < height; top += 4)
            for (uint32_t left = 0; left < width; left += 4) {
                Block block;
                for (uint32_t i = 0; i < 16; ++i) std::copy_n(picture.begin() + ptrdiff_t((size_t(std::min(top + i / 4, height - 1)) * width + std::min(left + i % 4, width - 1)) * 4), 4, block[i].begin());
                if (texture.format != kNoAlpha) put_values(out, block, texture.format == kNormalMap ? 1 : 0);  // the first direction of a normal map stands in place of alpha
                put_colours(out, block);
            }
        picture = smaller(picture, width, height);
    }
    texture.offset = 0, texture.size = uint32_t(out.size());
    return out;
}

// The pictures for the textures of one part, by their number.
std::map<size_t, fs::path> choose(const std::vector<Texture>& textures, const std::map<std::string, fs::path>& pictures) {
    std::map<size_t, fs::path> chosen;
    for (size_t i = 0; i < textures.size(); ++i)
        for (const std::string& name : {stem_of(textures[i].name) + "__tx2d_" + std::to_string(i), stem_of(textures[i].name)})
            if (const auto found = pictures.find(name); found != pictures.end()) {
                chosen.emplace(i, found->second);
                break;
            }
    return chosen;
}

// The part with other textures, and its pixels. What stays keeps its bytes.
void replace(Bytes& structure, Bytes& pixels, std::vector<Texture> textures, const std::map<size_t, fs::path>& chosen, uint32_t most) {
    std::set<size_t> starts{pixels.size()};
    for (const Texture& texture : textures) starts.insert(texture.offset);
    std::map<uint32_t, uint32_t> moved;
    Bytes out;
    for (size_t i = 0; i < textures.size(); ++i) {
        Texture& texture = textures[i];
        if (const auto picture = chosen.find(i); picture != chosen.end()) {
            const Bytes source = [&] {
                try {
                    return compress(picture->second, texture, most);
                } catch (const std::exception& error) {
                    throw std::runtime_error(utf8(picture->second.filename()) + ": " + error.what());
                }
            }();
            structure[texture.descriptor + 16] = uint8_t(texture.width >> 8), structure[texture.descriptor + 17] = uint8_t(texture.width);
            structure[texture.descriptor + 18] = uint8_t(texture.height >> 8), structure[texture.descriptor + 19] = uint8_t(texture.height);
            structure[texture.descriptor + 32] = texture.format;
            texture.flags &= ~0x80u;  // add_texture sets it for one whose pixels are in plain order
            add_texture(structure, texture, source, out, TextureUse::Stage);
            continue;
        }
        const auto [place, fresh] = moved.emplace(texture.offset, uint32_t(out.size()));
        if (fresh && texture.offset < pixels.size()) {
            out.insert(out.end(), pixels.begin() + ptrdiff_t(texture.offset), pixels.begin() + ptrdiff_t(*starts.upper_bound(texture.offset)));
            out.resize((out.size() + 0xFFF) & ~size_t(0xFFF));
        }
        write_u32(structure, texture.descriptor + 4, place->second);
    }
    write_u32(structure, 0x30, uint32_t(out.size()));
    pixels = std::move(out);
}

struct Stream {
    uint32_t start, size;
};

// The table's lists of vertices by name; `size` is that of vertex_streams.bin.
std::map<std::string, Stream> read_streams(const fs::path& table, size_t size) {
    std::istringstream stream = open_mod_file(table);
    std::string line;
    const auto next = [&] {
        if (!std::getline(stream, line)) return false;
        if (line.ends_with('\r')) line.pop_back();
        return true;
    };
    if (!next() || line != "vbuf_name\toffset\tsize") throw std::runtime_error("vertex_streams.tsv does not start with vbuf_name, offset, size");
    std::map<std::string, Stream> streams;
    while (next()) {
        if (line.empty()) continue;
        const size_t first = line.find('\t'), second = first == std::string::npos ? first : line.find('\t', first + 1);
        const auto number = [&](size_t from, size_t to, uint32_t& value) {
            const auto [end, error] = std::from_chars(line.data() + from, line.data() + to, value);
            return error == std::errc() && end == line.data() + to;
        };
        Stream one{};
        if (second == std::string::npos || !number(first + 1, second, one.start) || !number(second + 1, line.size(), one.size) || !one.size || one.start > size || one.size > size - one.start)
            throw std::runtime_error("vertex_streams.tsv has a line that does not fit vertex_streams.bin: " + line);
        streams[line.substr(0, first)] = one;
    }
    return streams;
}

// Puts the lists that the part has behind its other vertices. One of another size stays as it is, like in the original.
void add_streams(Bytes& structure, Bytes& vertices, const SprEntries& entries, const std::map<std::string, Stream>& streams, const Bytes& data) {
    for (const SprEntry& list : entries.list) {
        const auto found = list.type == "VBUF" && list.size >= 16 ? streams.find(list.name) : streams.end();
        if (found == streams.end() || read_u32(structure, list.at + 12) != found->second.size) continue;
        vertices.resize((vertices.size() + 31) & ~size_t(31));
        write_u32(structure, list.at + 8, uint32_t(vertices.size()));
        const auto start = data.begin() + ptrdiff_t(found->second.start);
        vertices.insert(vertices.end(), start, start + ptrdiff_t(found->second.size));
        write_u32(structure, 0x28, uint32_t(vertices.size()));
    }
}

// map_03.spr -> map_03.vram
Bytes& beside(PackedFile& packed, const PackedFile::Part& structure, const char* ending) {
    const std::string name = lower(structure.name.substr(0, structure.name.size() - 4) + ending);
    const auto part = std::ranges::find(packed.parts, name, [](const auto& one) { return lower(one.name); });
    if (part == packed.parts.end()) throw std::runtime_error(structure.name + " has no " + name);
    return part->data;
}

}  // namespace

void apply_stage_extras(fs::path& scene, fs::path& indices, fs::path& vertices, const fs::path& folder, const fs::path& cache) {
    std::map<std::string, fs::path> pictures;
    std::error_code error;
    std::string version = "rb2-port-stage-extras-v1";
    const auto watch = [&](const fs::path& file) { version += "\n" + utf8(file.filename()) + " " + std::to_string(fs::file_size(file)) + " " + std::to_string(fs::last_write_time(file).time_since_epoch().count()); };
    for (const auto& entry : fs::directory_iterator(folder / "Textures", error))
        if (lower(utf8(entry.path().extension())) == ".png" && is_own_file(entry.path(), folder)) pictures.emplace(stem_of(utf8(entry.path().filename())), entry.path());
    for (const auto& [name, file] : pictures) watch(file);
    const fs::path table = folder / "vertex_streams.tsv", bank = folder / "vertex_streams.bin";
    const bool has_streams = is_own_file(table, folder) && is_own_file(bank, folder);
    if (has_streams) watch(table), watch(bank);
    if (pictures.empty() && !has_streams) return;

    if (!is_converted({scene, indices, vertices}, cache, version)) {
        PackedFile structures = read_packed_file(scene), lists = read_packed_file(indices);
        const PackedFile pixels = read_packed_file(vertices);
        std::map<std::string, Stream> streams;
        Bytes data;
        if (has_streams) {
            std::istringstream stream = open_mod_file(bank);
            data.assign(std::istreambuf_iterator<char>(stream), {});
            streams = read_streams(table, data.size());
        }
        std::vector<std::map<size_t, fs::path>> chosen(structures.parts.size());
        for (size_t i = 0; i < structures.parts.size(); ++i) {
            auto& part = structures.parts[i];
            if (!lower(part.name).ends_with(".spr")) continue;
            const SprEntries entries(part.data);
            if (std::ranges::any_of(entries.list, [&](const SprEntry& list) { return list.type == "VBUF" && streams.contains(list.name); })) add_streams(part.data, beside(lists, part, ".ioram"), entries, streams, data);
            if (std::ranges::contains(entries.list, "TX2D", &SprEntry::type)) chosen[i] = choose(read_textures(part.data), pictures);
        }
        // Of the 64 MB for large files (read_stage) some must stay for the stage's other files, so pictures get smaller until they fit.
        constexpr size_t kRoom = 48u << 20;
        PackedFile new_structures, new_pixels;
        size_t size = SIZE_MAX;
        for (uint32_t most = 2048; most >= 256 && size > kRoom; most /= 2) {
            new_structures = structures, new_pixels = pixels, size = 0;
            for (size_t i = 0; i < chosen.size(); ++i)
                if (auto& part = new_structures.parts[i]; !chosen[i].empty()) replace(part.data, beside(new_pixels, part, ".vram"), read_textures(part.data), chosen[i], most);
            for (const auto& part : new_pixels.parts) size += part.data.size();
        }
        fs::create_directories(cache, error);
        for (const auto& [file, packed] : {std::pair{&scene, &new_structures}, {&indices, &lists}, {&vertices, &new_pixels}}) write_cache_file(cache / file->filename(), pack(*packed), ModFile(*file).encrypted());
        write_cache_file(cache / "adapter.version", Bytes(version.begin(), version.end()));
    }
    for (fs::path* const file : {&scene, &indices, &vertices}) *file = cache / file->filename();
}

}  // namespace rb2::modloader
