#include "ps3_stages.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <stdexcept>
#include <vector>

#include "mod_file.h"
#include "paths.h"
#include "ps3_convert.h"
#include "ps3_files.h"

namespace rb2::modloader {
namespace {

namespace fs = std::filesystem;
using Part = PackedFile::Part;

[[noreturn]] void fail(const std::string& message) { throw std::runtime_error(message); }

bool ends_with(const Part& part, std::string_view ending) { return lower(part.name).ends_with(ending); }
bool is_ps3(const Part& part) { return ends_with(part, ".spr") && part.data.size() >= 0x40 && std::memcmp(part.data.data(), "SPRP", 4) == 0; }

Part* find(PackedFile& packed, const std::string& name) {
    const auto part = std::ranges::find_if(packed.parts, [&](const Part& p) { return lower(p.name) == lower(name); });
    return part == packed.parts.end() ? nullptr : &*part;
}

// map_03.spr -> map_03.vram
std::string beside(const Part& structure, const char* ending) { return structure.name.substr(0, structure.name.size() - 4) + ending; }

// Something an .spr file describes: a texture, a shader, a list of vertices.
struct Entry {
    std::string type, name;
    size_t at, size;  // of its description
};

struct Entries {
    size_t descriptions;  // positions in a description count from here
    std::vector<Entry> list;
    explicit Entries(const Bytes& data) {
        const size_t types = read_u32(data, 8), names = 0x40 + size_t(read_u32(data, 0x14)), entries = names + read_u32(data, 0x18);
        descriptions = entries + read_u32(data, 0x1c);
        if (data.size() < 0x40 || descriptions > data.size() || types > (names - 0x40) / 12) fail("invalid SPR layout");
        size_t entry = entries;
        for (size_t type = 0x40; type < 0x40 + types * 12; type += 12) {
            const size_t count = read_u32(data, type + 8);
            if (count > (descriptions - entry) / 32) fail("the entries exceed their SPR declaration");
            for (size_t i = 0; i < count; ++i, entry += 32) {
                Entry found{{data.begin() + ptrdiff_t(type), data.begin() + ptrdiff_t(type + 4)}, {}, descriptions + read_u32(data, entry + 12), read_u32(data, entry + 16)};
                if (found.size && (found.at > data.size() || found.size > data.size() - found.at)) fail("an entry points outside the SPR");
                for (size_t c = names + read_u32(data, entry + 8); c < entries && data[c]; ++c) found.name += char(data[c]);
                list.push_back(std::move(found));
            }
        }
    }
};

// The vertices are the same on both consoles, but for the colours: RGBA there, ARGB here.
// The original knows only some layouts by heart and refuses the others, more than half of the PS3 game's own stages among them; this reads the layout.
// It also turns the whole colour around, which swaps red and blue; the same stages of both games show that only the last byte goes to the front.
void convert_colours(const Bytes& structure, const Entries& entries, Bytes& vertices) {
    const Bytes original = vertices;  // two lists may share their vertices
    for (const Entry& list : entries.list) {
        if (list.type != "VBUF") continue;
        if (list.size < 0x20) fail("the description of the vertices of " + list.name + " is too short");
        const size_t start = read_u32(structure, list.at + 8), count = read_u32(structure, list.at + 16), elements = read_u16(structure, list.at + 24);
        const size_t layout = entries.descriptions + read_u32(structure, list.at + 28);
        if (layout > structure.size() || elements * 20 > structure.size() - layout) fail("the layout of the vertices of " + list.name + " is outside the SPR");
        if (!count) continue;
        for (size_t element = layout; element < layout + elements * 20; element += 20) {
            constexpr uint16_t colour = 7;
            if (read_u16(structure, element + 12) != colour) continue;
            const size_t stride = read_u16(structure, element + 14), first = start + read_u32(structure, element + 16);
            if (stride < 4 || first + (count - 1) * stride + 4 > vertices.size()) fail("the vertices of " + list.name + " are outside the IORAM");
            for (size_t at = first; at < first + count * stride; at += stride) std::rotate_copy(original.begin() + ptrdiff_t(at), original.begin() + ptrdiff_t(at + 3), original.begin() + ptrdiff_t(at + 4), vertices.begin() + ptrdiff_t(at));
        }
    }
}

struct Shader {
    Bytes program, description;
};
using Shaders = std::map<std::string, Shader>;  // by key_of, and again with the part of the stage in front: map_03_scatter.spr has programs of its own

bool is_shader(const Entry& entry) { return entry.type == "VSHD" || entry.type == "PSHD"; }
// Some shaders of the same name exist for vertices of two layouts, which their descriptions tell by their size.
std::string key_of(const Entry& shader) { return shader.type + std::to_string(shader.size) + ":" + lower(shader.name); }

// Where a shader's program is, from the start of the .spr.
std::pair<size_t, size_t> program_of(const Bytes& data, const Entries& entries, const Entry& shader) {
    const size_t start = entries.descriptions + read_u32(data, shader.at + 4), size = read_u32(data, shader.at + 12);
    if (shader.size < 16 || start > data.size() || size > data.size() - start) fail("the program of the shader " + shader.name + " is outside the SPR");
    return {start, size};
}

void collect_shaders(const PackedFile& stage, Shaders& shaders) {
    for (const Part& part : stage.parts) {
        if (!ends_with(part, ".spr")) continue;
        const Entries entries(part.data);
        for (const Entry& entry : entries.list) {
            if (!is_shader(entry)) continue;
            const auto [start, size] = program_of(part.data, entries, entry);
            const auto bytes = [&](size_t at, size_t count) { return Bytes(part.data.begin() + ptrdiff_t(at), part.data.begin() + ptrdiff_t(at + count)); };
            const Shader shader{bytes(start, size), bytes(entry.at, entry.size)};
            shaders.try_emplace(key_of(entry), shader);
            shaders.try_emplace(lower(part.name) + key_of(entry), shader);
        }
    }
}

// Puts the Xbox 360's shader of the same name in the place of each. It is smaller, so everything else stays where it is.
void convert_shaders(Part& part, const Entries& entries, const Shaders& shaders) {
    Bytes& structure = part.data;
    for (const Entry& entry : entries.list) {
        if (!is_shader(entry)) continue;
        const auto of_part = shaders.find(lower(part.name) + key_of(entry));
        const Shader& shader = of_part != shaders.end() ? of_part->second : shaders.at(key_of(entry));
        const size_t start = program_of(structure, entries, entry).first;
        // The program lies in front of its description.
        const size_t place = entry.at < shader.program.size() ? 0 : (entry.at - shader.program.size()) & ~size_t(15);
        if (start > entry.at || place < start) fail("the game's shader " + entry.name + " does not fit in the place of the PS3's");
        std::fill(structure.begin() + ptrdiff_t(start), structure.begin() + ptrdiff_t(entry.at), uint8_t(0));
        std::ranges::copy(shader.program, structure.begin() + ptrdiff_t(place));
        std::ranges::copy(shader.description, structure.begin() + ptrdiff_t(entry.at));
        write_u32(structure, entry.at + 4, uint32_t(place - entries.descriptions));
        write_u32(structure, entry.at + 8, uint32_t(place - entries.descriptions));
        write_u32(structure, entry.at + 12, uint32_t(shader.program.size()));
    }
}

std::string stage_name(uint32_t number) { return std::string("map_") + char('0' + number / 10) + char('0' + number % 10); }

// Looks in the game's own stage first, then in all others.
Shaders find_shaders(const PackedFile& scene, const PackedFile& own, const DiscFile& disc) {
    std::map<std::string, std::string> missing;  // and the name as the mod has it
    for (const Part& part : scene.parts)
        if (is_ps3(part))
            for (const Entry& entry : Entries(part.data).list)
                if (is_shader(entry)) missing.emplace(key_of(entry), entry.name);
    Shaders shaders;
    collect_shaders(own, shaders);
    const auto left = [&] { return std::erase_if(missing, [&](const auto& shader) { return shaders.contains(shader.first); }), !missing.empty(); };
    for (uint32_t number = 0; left() && number < 15; ++number) collect_shaders(read_packed_data(disc(stage_name(number) + ".zpak")), shaders);
    if (left()) fail("the game has no shader " + missing.begin()->second);
    return shaders;
}

// The parts of the game's own stage, in its order, with the mod's data. What the mod leaves out stays the game's own.
PackedFile fill_in(PackedFile own, PackedFile& mod) {
    for (Part& part : mod.parts) {
        Part* const place = find(own, part.name);
        if (!place) fail("the game's stage has no " + part.name);
        place->data = std::move(part.data);
    }
    return own;
}

// Writes the converted files to `cache`.
void convert(PackedFile& structures, const fs::path& scene, const fs::path& indices, const fs::path& vertices, const std::string& name, bool own_light, const DiscFile& disc, const fs::path& cache) {
    if (!disc) fail("the player's own disc is needed for it");
    const PackedFile own = read_packed_data(disc(name + ".zpak"));
    const Shaders shaders = find_shaders(structures, own, disc);
    PackedFile lists = read_packed_file(indices), pixels = read_packed_file(vertices);
    for (Part& part : structures.parts) {
        if (own_light && ends_with(part, ".dat"))
            for (const Part& light : own.parts)
                if (lower(light.name) == lower(part.name)) part.data = light.data;
        if (!is_ps3(part)) continue;
        const Entries entries(part.data);
        if (std::ranges::contains(entries.list, "VBUF", &Entry::type)) {
            Part* const list = find(lists, beside(part, ".ioram"));
            if (!list) fail(part.name + " has no " + beside(part, ".ioram"));
            convert_colours(part.data, entries, list->data);
        }
        convert_shaders(part, entries, shaders);
        Part* const vram = find(pixels, beside(part, ".vram"));
        if (!vram) fail(part.name + " has no " + beside(part, ".vram"));
        convert_ps3_textures(part.data, vram->data, TextureUse::Stage);
    }

    std::error_code error;
    fs::create_directories(cache, error);
    const auto write = [&](const fs::path& file, const PackedFile& packed) { write_cache_file(cache / file.filename(), pack(packed), ModFile(file).encrypted()); };
    write(scene, fill_in(own, structures));
    write(indices, fill_in(read_packed_data(disc(name + "_i.zpak")), lists));
    write(vertices, fill_in(read_packed_data(disc(name + "_v.zpak")), pixels));
}

}  // namespace

bool convert_ps3_stage(fs::path& scene, fs::path& indices, fs::path& vertices, uint32_t base, bool own_light, const DiscFile& disc, const fs::path& cache) {
    const std::string name = stage_name(base), version = "rb2-port-ps3-stage-v1 " + name + (own_light ? " own light" : "");
    if (!is_converted({scene, indices, vertices}, cache, version)) {
        PackedFile structures = read_packed_file(scene);
        if (std::ranges::none_of(structures.parts, is_ps3)) return false;
        try {
            convert(structures, scene, indices, vertices, name, own_light, disc, cache);
            write_cache_file(cache / "adapter.version", Bytes(version.begin(), version.end()));
        } catch (const std::exception& error) {
            fail(std::string("it cannot be converted from the PS3 game: ") + error.what());
        }
    }
    for (fs::path* const file : {&scene, &indices, &vertices}) *file = cache / file->filename();
    return true;
}

}  // namespace rb2::modloader
