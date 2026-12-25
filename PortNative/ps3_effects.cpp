#include "ps3_effects.h"

#include <algorithm>
#include <set>
#include <stdexcept>
#include <string>

#include "mod_file.h"
#include "packed_file.h"
#include "paths.h"
#include "ps3_convert.h"
#include "ps3_files.h"

namespace rb2::modloader {
namespace {

namespace fs = std::filesystem;
using Part = PackedFile::Part;

[[noreturn]] void fail(const std::string& message) { throw std::runtime_error(message); }

bool ends_with(const Part& part, std::string_view ending) { return lower(part.name).ends_with(ending); }

Part* find(PackedFile& packed, std::string_view start, std::string_view ending) {
    const auto part = std::ranges::find_if(packed.parts, [&](const Part& p) { return lower(p.name).starts_with(start) && ends_with(p, ending); });
    return part == packed.parts.end() ? nullptr : &*part;
}

std::string without_ending(const std::string& name, size_t length) { return name.substr(0, name.size() - length); }

PackedFile read_nested(const Part& part, const char* what) try {
    return read_nested_file(part.data);
} catch (const std::runtime_error& error) {
    fail(std::string("PS3 ") + what + " nested effect package is invalid: " + error.what());
}

// Puts the package back into its part, which keeps at least its old size.
void put_back(Part& part, const PackedFile& packed) {
    const size_t size = part.data.size();
    part.data = pack(packed);
    part.data.resize(std::max(part.data.size(), size));
}

// A package of one effect, with textures in it.
struct Effect {
    size_t part;  // its place in the package with all effects
    PackedFile packed;
    std::vector<size_t> structures;  // the .spr parts
};

std::vector<Effect> find_effects(const PackedFile& package) {
    std::vector<Effect> effects;
    for (size_t i = 0; i < package.parts.size(); ++i) {
        if (!ends_with(package.parts[i], ".pak")) continue;
        Effect effect{i, {}, {}};
        try {
            effect.packed = read_nested_file(package.parts[i].data);
        } catch (const std::runtime_error&) {
            continue;  // left as it is
        }
        for (size_t k = 0; k < effect.packed.parts.size(); ++k)
            if (ends_with(effect.packed.parts[k], ".spr")) effect.structures.push_back(k);
        if (!effect.structures.empty()) effects.push_back(std::move(effect));
    }
    return effects;
}

void convert(Part& structure, Part& pixels, const char* what, TextureUse use = TextureUse::Effect) try {
    convert_ps3_textures(structure.data, pixels.data, use);
} catch (const std::runtime_error& error) {
    fail(std::string("PS3 ") + what + " effect conversion failed: " + error.what());
}

fs::path write(PackedFile& packed, uint32_t alignment, const fs::path& file, const fs::path& cache) {
    packed.alignment = alignment;
    std::error_code error;
    fs::create_directories(cache, error);
    const fs::path made = cache / file.filename();
    write_cache_file(made, pack(packed), ModFile(file).encrypted());
    return made;
}

void write_version(const fs::path& cache, std::string_view version) { write_cache_file(cache / "adapter.version", Bytes(version.begin(), version.end())); }

// Whether the attack's program has a version for this console: "_ps3.pak" or "_360.pak".
bool has_program(const Part& operation, std::string_view ending) try {
    return std::ranges::any_of(read_nested_file(operation.data).parts, [&](const Part& part) { return ends_with(part, ending); });
} catch (const std::runtime_error&) {
    return false;
}

void take_program_from_base_game(Part& operation, const fs::path& retail, const DiscFile& disc) {
    const std::string ending = lower(without_ending(operation.name, 4)) + ".zpak";  // the extracted files have a number in front
    fs::path found;
    if (!disc) {
        if (!is_folder(retail)) fail("PS3 skill operation requires the extracted Xbox retail blast catalog");
        std::error_code error;
        for (fs::directory_iterator it(retail, error), end; !error && it != end; it.increment(error)) {
            const std::string name = lower(utf8(it->path().filename()));
            if (name.ends_with(ending) && is_file(it->path()) && (found.empty() || name < lower(utf8(found.filename())))) found = it->path();
        }
        if (error) fail("could not scan the Xbox retail blast catalog");
        if (found.empty()) fail("no Xbox retail counterpart exists for PS3 operation " + operation.name);
    }
    PackedFile packed;
    try {
        packed = disc ? read_packed_data(disc(ending)) : read_packed_file(found);
    } catch (const std::runtime_error& problem) {
        fail(std::string("Xbox retail skill operation is invalid: ") + problem.what());
    }
    const auto source = std::ranges::find_if(packed.parts, [&](const Part& part) { return lower(part.name) == lower(operation.name); });
    if (source == packed.parts.end() || !has_program(*source, "_360.pak")) fail("Xbox retail counterpart does not contain a native operation payload");
    operation.data = source->data;
}

}  // namespace

bool convert_ps3_moveset(fs::path& operation, fs::path& pixels, const fs::path& cache) {
    PackedFile packed_operation = read_packed_file(operation), packed_pixels = read_packed_file(pixels);
    if (packed_operation.alignment == 0x800 && packed_pixels.alignment == 0x1000) return false;  // as the Xbox 360 has them

    Part* effect_part = find(packed_operation, "effect_chara_", "_m.pak");
    Part* pixels_part = find(packed_pixels, "effect_chara_", "_v.pak");
    if (!effect_part || !pixels_part) fail("PS3 moveset pair is missing effect M or V package");
    PackedFile package = read_nested(*effect_part, "moveset"), pixels_package = read_nested(*pixels_part, "moveset");

    std::vector<Effect> effects = find_effects(package);
    std::set<const Part*> used;
    for (Effect& effect : effects) {
        for (size_t index : effect.structures) {
            Part& structure = effect.packed.parts[index];
            const std::string name = lower(without_ending(structure.name, 4)) + ".vram";
            const auto vram = std::ranges::find_if(pixels_package.parts, [&](const Part& part) { return lower(part.name) == name; });
            if (vram == pixels_package.parts.end()) fail("PS3 moveset effect has no matching VRAM entry for " + structure.name);
            if (!used.insert(&*vram).second) fail("PS3 moveset effect reuses one VRAM entry more than once");
            convert(structure, *vram, "moveset");
        }
    }
    if (effects.empty()) fail("PS3 moveset effect package contains no SPR metadata");

    for (const Effect& effect : effects) put_back(package.parts[effect.part], effect.packed);
    put_back(*effect_part, package);
    pixels_part->name = without_ending(effect_part->name, 6) + "_v.pak";
    pixels_package.alignment = 0x1000;
    pixels_part->data = pack(pixels_package);

    operation = write(packed_operation, 0x800, operation, cache);
    pixels = write(packed_pixels, 0x1000, pixels, cache);
    write_version(cache, "ps3-moveset-vram-v1 rb2-port-2");
    return true;
}

bool convert_ps3_attack(fs::path& operation, fs::path& ioram, fs::path& pixels, const fs::path& retail, const DiscFile& disc, const fs::path& cache) {
    PackedFile packed_operation = read_packed_file(operation), packed_ioram = read_packed_file(ioram), packed_pixels = read_packed_file(pixels);
    Part* program = find(packed_operation, "operate_blast_chara_", ".pak");
    const bool for_ps3 = program && has_program(*program, "_ps3.pak");
    if (program && !for_ps3 && has_program(*program, "_360.pak")) return false;
    if (!program) fail("PS3 blast package is missing its operation payload");
    if (for_ps3) take_program_from_base_game(*program, retail, disc);

    Part* effect_part = find(packed_operation, "effect_blast_chara_", "_m.pak");
    Part* ioram_part = find(packed_ioram, "", "_i.pak");
    Part* pixels_part = find(packed_pixels, "", "_v.pak");
    if (!effect_part || !ioram_part || !pixels_part) fail("PS3 blast triplet is missing effect M, I or V package");
    PackedFile package = read_nested(*effect_part, "blast"), ioram_package = read_nested(*ioram_part, "blast"), pixels_package = read_nested(*pixels_part, "blast");

    // Here the names do not have to match: the first .spr belongs to the first .vram, and so on.
    std::vector<Effect> effects = find_effects(package);
    std::vector<Part*> structures, vrams;
    for (Effect& effect : effects)
        for (size_t index : effect.structures) structures.push_back(&effect.packed.parts[index]);
    for (Part& part : pixels_package.parts)
        if (ends_with(part, ".vram")) vrams.push_back(&part);

    // Four attacks of the PS3 game also have an object, such as a rock, whose .spr is not in a package of its own. The original refuses those.
    for (Part& object : package.parts) {
        if (!ends_with(object, ".spr")) continue;
        const std::string name = lower(without_ending(object.name, 4)) + ".vram";
        const auto vram = std::ranges::find_if(vrams, [&](const Part* part) { return lower(part->name) == name; });
        if (vram == vrams.end()) continue;
        convert(object, **vram, "blast", TextureUse::Character);
        vrams.erase(vram);
    }
    if (!structures.empty() && structures.size() != vrams.size()) fail("PS3 blast effect SPR/VRAM counts do not match");
    for (size_t i = 0; i < structures.size(); ++i) {
        vrams[i]->name = without_ending(structures[i]->name, 4) + ".vram";
        convert(*structures[i], *vrams[i], "blast");
    }

    for (const Effect& effect : effects) put_back(package.parts[effect.part], effect.packed);
    const std::string name = without_ending(effect_part->name, 6);
    ioram_part->name = name + "_i.pak";
    pixels_part->name = name + "_v.pak";
    ioram_package.alignment = pixels_package.alignment = 0x1000;
    put_back(*effect_part, package);
    ioram_part->data = pack(ioram_package);
    pixels_part->data = pack(pixels_package);

    operation = write(packed_operation, 0x800, operation, cache);
    ioram = write(packed_ioram, 0x1000, ioram, cache);
    pixels = write(packed_pixels, 0x1000, pixels, cache);
    write_version(cache, "ps3-blast-vram-v11 rb2-port-2");
    return true;
}

}  // namespace rb2::modloader
