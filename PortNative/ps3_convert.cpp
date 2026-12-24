#include "ps3_convert.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <optional>
#include <stdexcept>

#include "paths.h"
#include "ps3_files.h"

namespace rb2::modloader {

size_t tiled_offset(uint32_t x, uint32_t y, uint32_t width, uint32_t shift) {
    const uint32_t inner = ((x & 7) + (y & 14) * 4) << shift;
    const uint32_t part = ((y & 1) << 4 | (inner & 15)) + (inner & ~15u) * 2 + (((width + 31) / 32 * (y / 32) + x / 32) << (shift + 7));
    return ((part & 0x3f) | (((x >> 3) + (y >> 2 & 2)) * 0x40 & 0xff) | (y & 16) << 7) + (part & ~0x1ffu) * 8 + (part & 0x1c0) * 4;
}

namespace {

[[noreturn]] void fail(const char* message) { throw std::runtime_error(message); }

void write_u16(Bytes& data, size_t at, uint32_t value) {
    data[at] = uint8_t(value >> 8);
    data[at + 1] = uint8_t(value);
}

// Where the lists in an .spr file are: list of types, names, entries of 32 bytes, descriptions.
struct Layout {
    size_t types, names, entries, entries_size, descriptions;
    explicit Layout(const Bytes& data)
        : types(read_u32(data, 8)), names(0x40 + size_t(read_u32(data, 0x14))), entries(names + read_u32(data, 0x18)), entries_size(read_u32(data, 0x1c)), descriptions(entries + entries_size) {}
};

bool is_type(const Bytes& data, size_t type, const char* name) { return std::memcmp(data.data() + type, name, 4) == 0; }

std::string text_at(const Bytes& data, size_t at) {
    std::string text;
    while (at < data.size() && data[at]) text += char(data[at++]);
    return text;
}

// "Driven" animations saved from memory hold addresses that count from an old base; make them count from 0.
void rebase_driven_animations(Bytes& data) {
    check_structure(data);
    const Layout layout(data);
    if (layout.types > (data.size() - 0x40) / 12 || layout.descriptions > data.size()) fail("invalid SPRP DRVN table layout");
    size_t used = 0;
    for (size_t type = 0x40; type < 0x40 + layout.types * 12; type += 12) {
        const size_t count = read_u32(data, type + 8);
        if (used + count * 32 > layout.entries_size) fail("SPRP DRVN data table exceeds its declaration");
        for (size_t entry = layout.entries + used; is_type(data, type, "DRVN") && entry < layout.entries + used + count * 32; entry += 32) {
            const size_t at = layout.descriptions + read_u32(data, entry + 12);
            const uint32_t size = read_u32(data, entry + 16);
            if (at > data.size() || size < 12 || size > data.size() - at) fail("SPRP DRVN payload points outside the package");
            const uint32_t state = read_u32(data, at), first = read_u32(data, at + 8);
            if (state == 0) continue;
            if (state != 1) fail("SPRP DRVN has an unsupported relocation state");
            if (first < 12) fail("SPRP DRVN relocated base is invalid");
            const uint32_t base = first - 12;
            if (base % 16 != 0 || base > UINT32_MAX - size) fail("SPRP DRVN relocated range is invalid");
            for (size_t word = at; word + 4 <= at + size; word += 4) {
                const uint32_t value = read_u32(data, word);
                if (value >= base && value < base + size) write_u32(data, word, value - base);
            }
            if (read_u32(data, at + 8) != 12) fail("SPRP DRVN contains no coherent relocated pointers");
            write_u32(data, at, 0);
        }
        used += count * 32;
    }
}

// A one-row strip of grey pixels: the light ramp that shades characters like a drawing.
bool is_grey_ramp(const Texture& texture, const Bytes& pixels) {
    if (texture.format != 0 || texture.height != 1 || texture.width == 0) return false;
    const size_t used = size_t(texture.width) * 4;
    if (texture.offset > pixels.size() || texture.size > pixels.size() - texture.offset || used > texture.size) return false;
    for (size_t at = texture.offset; at < texture.offset + used; at += 4)
        if (pixels[at + 1] != pixels[at + 2] || pixels[at + 1] != pixels[at + 3]) return false;
    return true;
}

// PS3 materials may lack the TOONMAP texture that the game needs: some misspell it, others only have the ramp for glowing parts.
void repair_materials(Bytes& data, const std::vector<Texture>& textures, const Bytes& pixels) {
    const Layout layout(data);
    std::optional<uint32_t> toon_map;  // where the word is in the list of names
    for (size_t at = layout.names; at < layout.entries && !toon_map; at += text_at(data, at).size() + 1)
        if (text_at(data, at) == "TOONMAP") toon_map = uint32_t(at - layout.names);
    if (!toon_map) return;

    size_t type = 0x40, entry = layout.entries;
    for (; type < 0x40 + layout.types * 12 && !is_type(data, type, "MTRL"); type += 12) entry += size_t(read_u32(data, type + 8)) * 32;
    if (type >= 0x40 + layout.types * 12) return;

    for (size_t left = read_u32(data, type + 8); left; --left, entry += 32) {
        if (entry > data.size() || data.size() - entry < 32) fail("truncated SPRP material entry table");
        const size_t at = layout.descriptions + read_u32(data, entry + 12), size = read_u32(data, entry + 16);
        if (size < 0xc0 || at > data.size() || size > data.size() - at) continue;

        std::optional<size_t> free_slot;
        std::optional<uint32_t> ramp;
        bool has_toon_map = false;
        for (size_t slot = at + 0x70; slot < at + 0xc0; slot += 8) {
            const uint32_t use = read_u32(data, slot), texture = read_u32(data, slot + 4);
            if (use == 0 && texture == 0) {
                if (!free_slot) free_slot = slot;
                continue;
            }
            const std::string name = text_at(data, layout.names + use);
            if (name == "INCANDESCENCEMAP_RAMP") ramp = texture;
            if (name == "TOONAMP") write_u32(data, slot, *toon_map);
            if (name == "TOONMAP" || name == "TOONAMP") has_toon_map = true;
        }
        if (!free_slot || !ramp || has_toon_map) continue;
        const std::string name = lower(text_at(data, layout.names + *ramp));
        const auto texture = std::ranges::find_if(textures, [&](const Texture& t) { return lower(t.name) == name; });
        if (texture == textures.end() || !is_grey_ramp(*texture, pixels)) continue;
        write_u32(data, *free_slot, *toon_map);
        write_u32(data, *free_slot + 4, *ramp);
    }
}

// The green channel of a compressed colour block, as a block with one channel: normal maps need only two channels.
void green_to_single_channel(uint8_t* block) {
    const auto green = [&](int at) {
        const uint8_t six = (block[at] | block[at + 1] << 8) >> 5 & 0x3f;
        return uint8_t(six << 2 | six >> 4);
    };
    uint8_t colors[4] = {green(0), green(2), 0, 0};
    const auto raw = [&](int at) { return block[at] | block[at + 1] << 8; };
    if (raw(0) > raw(2)) {
        colors[2] = uint8_t((colors[0] * 2 + colors[1] + 1) / 3);
        colors[3] = uint8_t((colors[1] * 2 + colors[0] + 1) / 3);
    } else {
        colors[2] = uint8_t((colors[0] + colors[1]) / 2);
    }
    uint8_t values[16];
    for (int i = 0; i < 16; ++i) values[i] = colors[block[4 + i / 4] >> (i % 4 * 2) & 3];

    const int high = *std::ranges::max_element(values), low = *std::ranges::min_element(values);
    int levels[8] = {high, low};
    for (int i = 2; i < 8; ++i) levels[i] = (high * (8 - i) + low * (i - 1) + 3) / 7;
    uint64_t packed = uint64_t(high) | uint64_t(low) << 8;
    for (int i = 0; i < 16; ++i) {
        const auto nearest = std::ranges::min_element(levels, {}, [&](int level) { return std::abs(level - values[i]); });
        packed |= uint64_t(high == low ? 0 : nearest - levels) << (16 + i * 3);
    }
    for (int i = 0; i < 8; ++i) block[i] = uint8_t(packed >> (i * 8));
}

// Plain pixels lie in Z-shaped order on the PS3: the bits of x and y take turns, until the smaller side has no more.
Bytes unswizzle(const uint8_t* source, uint32_t width, uint32_t height) {
    Bytes rows(size_t(width) * height * 4);
    for (uint32_t i = 0; i < width * height; ++i) {
        uint32_t x = 0, y = 0;
        for (uint32_t from = 0, bit = 1; bit < std::max(width, height); bit <<= 1) {
            if (bit < width) x |= (i >> from++ & 1) * bit;
            if (bit < height) y |= (i >> from++ & 1) * bit;
        }
        std::copy_n(source + size_t(i) * 4, 4, rows.begin() + (ptrdiff_t(y) * width + x) * 4);
    }
    return rows;
}

// A part of the pixels for one or more sizes of a texture, in blocks.
struct Page {
    size_t start;
    uint32_t width;
};

Page add_page(Bytes& out, uint32_t width, uint32_t height, uint32_t shift) {
    const uint32_t across = std::max(32u, 256u >> shift);  // no row is shorter than 256 bytes
    const Page page{out.size(), (width + across - 1) & ~(across - 1)};
    out.resize(page.start + (size_t(page.width) * ((height + 31) & ~31u) << shift));
    return page;
}

// Puts one size of a texture at `left` and `top` of a page, its blocks in the order of the Xbox 360 (`tiled`) or row by row.
void put_blocks(Bytes& out, Page page, uint32_t left, uint32_t top, const uint8_t* source, uint32_t width, uint32_t height, uint32_t shift, TextureUse use, bool normal_map, bool tiled) {
    const size_t block_size = size_t(1) << shift;
    for (uint32_t y = 0; y < height; ++y) {
        for (uint32_t x = 0; x < width; ++x, source += block_size) {
            const size_t at = page.start + (tiled ? tiled_offset(left + x, top + y, page.width, shift) : (size_t(top + y) * page.width + left + x) << shift);
            if (at + block_size > out.size()) fail("Xenos tiled texture offset exceeds its level");
            uint8_t block[16];
            std::copy_n(source, block_size, block);
            if (normal_map) green_to_single_channel(block + 8);
            if (normal_map && use == TextureUse::Stage) std::swap_ranges(block, block + 8, block + 8);  // the shaders of stages take the channels the other way round
            for (size_t i = 0; i < block_size; ++i) out[at + i] = block[shift == 2 ? i : i ^ 1];  // plain pixels are the same on both consoles
        }
    }
}

constexpr uint32_t not_tiled = 0x80;  // in a texture's flags

void convert_texture(Bytes& structure, const Texture& texture, const Bytes& pixels, Bytes& out, TextureUse use) {
    if (texture.offset > pixels.size() || texture.size > pixels.size() - texture.offset) fail("TX2D texture points outside PS3 VRAM");
    const uint8_t* source = pixels.data() + texture.offset;
    const size_t start = out.size();
    uint32_t flags = texture.flags, mips = texture.mips;

    // The original converts only those of 16 by 16 and leaves the others scrambled.
    const bool plain = use == TextureUse::Stage && texture.format == 0 && texture.height > 1 && std::has_single_bit(texture.width) && std::has_single_bit(texture.height);
    if (!plain && !is_block_format(texture.format)) {
        out.insert(out.end(), source, source + texture.size);
        if (texture.format == 0 && texture.height == 1) {
            out.resize(start + std::max<size_t>(texture.size, 0x8000));
            flags += not_tiled;
        } else {
            out.resize(start + ((size_t(texture.size) + 0xfff) & ~size_t(0xfff)));
        }
    } else {
        const bool small_blocks = texture.format == 8 || texture.format == 15;
        const uint32_t shift = plain ? 2 : small_blocks ? 3 : 4;
        uint32_t most = 1;  // the game wants no sizes below 64 pixels
        for (uint32_t size = std::max(texture.width, texture.height); size > 0x40; size >>= 1) ++most;
        const uint32_t smaller = std::min(texture.width, texture.height);
        // From 16 pixels on the console looks for all sizes in one page, side by side or below each other: the Xbox 360's own files are like that. The original
        // gives each a page of its own, and the smallest sizes of effects another order than the others, so that these look broken from far away.
        // shortcut: the fourth and later sizes in that page are left out, they have other places; no texture of the disc has them.
        const uint32_t shared = std::max(uint32_t(std::bit_width(smaller - 1u)), 4u) - 4;
        mips = std::max(std::min({mips, most, shared + 3}), 1u);
        const bool tiled = use == TextureUse::Character || (use == TextureUse::Stage ? smaller : std::max(texture.width, texture.height)) > 0x40;
        Page page{};
        size_t used = 0;
        uint32_t width = texture.width, height = texture.height;
        for (uint32_t mip = 0; mip < mips; ++mip, width = half(width), height = half(height)) {
            const uint32_t across = plain ? width : std::max((width + 3) / 4, 1u), down = plain ? height : std::max((height + 3) / 4, 1u);
            const size_t size = size_t(across) * down << shift;
            if (size > texture.size - used) fail("PS3 texture mip chain is truncated");
            const Bytes rows = plain ? unswizzle(source + used, width, height) : Bytes();
            const auto put = [&](uint32_t left, uint32_t top) { put_blocks(out, page, left, top, plain ? rows.data() : source + used, across, down, shift, use, texture.format == 32, tiled); };
            if (mip <= shared) page = add_page(out, across, down, shift);
            if (mip < shared || mip == 0) put(0, 0);
            if (mip >= shared) {
                const uint32_t aside = (16u >> (mip - shared)) / (plain ? 1 : 4);
                std::bit_ceil(texture.width) > std::bit_ceil(texture.height) ? put(0, aside) : put(aside, 0);
            }
            used += size;
        }
        if (use == TextureUse::Character) out.resize(out.size() + (size_t(small_blocks ? 0x2000 : 0x4000) << (texture.width == texture.height)));
        if (!tiled) flags |= not_tiled;
    }
    if (out.size() > UINT32_MAX) fail("normalized PS3 VRAM is too large");

    write_u32(structure, texture.descriptor, flags);
    write_u32(structure, texture.descriptor + 4, uint32_t(start));
    write_u32(structure, texture.descriptor + 12, uint32_t(out.size() - start));
    write_u16(structure, texture.descriptor + 22, mips);
}

}  // namespace

void convert_ps3_textures(Bytes& structure, Bytes& pixels, TextureUse use) {
    rebase_driven_animations(structure);
    const std::vector<Texture> textures = read_textures(structure);
    if (std::memcmp(structure.data(), "SPRP", 4) == 0) repair_materials(structure, textures, pixels);
    Bytes out;
    for (const Texture& texture : textures) convert_texture(structure, texture, pixels, out, use);
    write_u32(structure, 0x30, uint32_t(out.size()));
    std::memcpy(structure.data(), "SPR3", 4);
    pixels = std::move(out);
}

}  // namespace rb2::modloader
