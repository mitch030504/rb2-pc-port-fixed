#include "model_files.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <tuple>

#include "asset_name.h"
#include "mod_file.h"
#include "paths.h"
#include "ps3_files.h"
#include "third_party/nlohmann/json.hpp"
#include "xv2_model.h"

namespace rb2::modloader {
namespace {

namespace fs = std::filesystem;

// The kinds that this port does not use, and why.
const std::map<std::string, std::string> kUnused = {
    {".szchar", "a model from Sparking! ZERO, which needs that game's compiled shaders; this port shows the mod's normal model instead"},
    {".szshade", "the look of a model from Sparking! ZERO, which needs that game's compiled shaders"},
    {".xv2anim", "animations from Xenoverse 2 are not supported"},
    {".xv2pack", "effects from Xenoverse 2, which need that game's compiled shaders"},
    {".utfur", "fur of a model from Ultimate Tenkaichi is not supported"},
};

Bytes read_file(const fs::path& path) {
    std::istringstream stream = open_mod_file(path);
    return {std::istreambuf_iterator<char>(stream), {}};
}

// chara_304_1p, chara_304_D_1p; some kinds also have chara_304 for all costumes
ModelName name_of(const fs::path& file, bool or_all = false) {
    ModelName out{.file = file};
    const auto number = [](std::string_view text, uint32_t& value) {
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
        return error == std::errc() && end == text.data() + text.size();
    };
    const std::string name = lower(utf8(file.stem()));
    if (or_all && name.size() == 9 && name.starts_with("chara_") && number(name.substr(6), out.character)) return out;
    const size_t last = name.rfind('_');
    out.damaged = name.size() > 11 && name.compare(9, 3, "_d_") == 0;
    if (!name.starts_with("chara_") || last != (out.damaged ? 11u : 9u) || !name.ends_with('p') || !number(name.substr(6, 3), out.character) ||
        !number(name.substr(last + 1, name.size() - last - 2), out.costume))
        throw std::runtime_error("its name does not say which model it is for, as chara_304_1p does");
    return out;
}

// Forms/304_name/costume_glow.json is for form 304.
uint32_t form_of(const fs::path& file) {
    const std::string form = utf8(file.parent_path().filename());
    uint32_t number = 0;
    if (lower(utf8(file.parent_path().parent_path().filename())) != "forms" || form.size() < 3 || std::from_chars(form.data(), form.data() + 3, number).ptr != form.data() + 3)
        throw std::runtime_error("it is not in a folder such as Forms/304_name");
    return number;
}

// {"no_glow": [1, 3]}: costumes.
std::vector<ModelName> read_costume_glow(const fs::path& file) {
    const uint32_t number = form_of(file);
    std::vector<ModelName> without_glow;
    const auto root = nlohmann::json::parse(read_file(file));
    for (const auto& costume : root.at("no_glow")) {
        const auto value = costume.get<int64_t>();
        if (value < 1 || value > 8) throw std::runtime_error("no_glow is a list of costumes from 1 to 8");
        without_glow.push_back({.file = file, .character = number, .costume = uint32_t(value)});
    }
    return without_glow;
}

}  // namespace

bool ModelFiles::glows(const fs::path& folder, uint32_t character, uint32_t costume) const {
    return std::ranges::none_of(without_glow, [&](const ModelName& m) { return m.character == character && m.costume == costume && (folder.empty() || is_inside(m.file, folder)); });
}

std::vector<const SwingChain*> ModelFiles::swings(const fs::path& folder, uint32_t character) const {
    std::vector<const SwingChain*> chains;
    const auto add = [&](const std::vector<ModelSwings>& files) {
        const auto file = std::ranges::find_if(files, [&](const ModelSwings& f) { return f.character == character && (folder.empty() || is_inside(f.file, folder)); });
        if (file == files.end()) return;
        for (const SwingChain& chain : file->chains) chains.push_back(&chain);
    };
    add(swinging);
    if (std::ranges::none_of(chains, &SwingChain::tail)) add(tails);
    return chains;
}

const ModelFace* ModelFiles::face(const fs::path& folder, uint32_t character, uint32_t costume, bool damaged) const {
    const ModelFace* best = nullptr;
    // The own costume first, then the lowest number; the same clothes first, then whole ones.
    const auto rank = [&](const ModelFace& f) { return std::tuple(f.costume != costume, f.damaged && !damaged, f.damaged != damaged, f.costume); };
    for (const ModelFace& f : faces)
        if (f.character == character && (folder.empty() || is_inside(f.file, folder)) && (!best || rank(f) < rank(*best))) best = &f;
    return best;
}

const ModelShapes* ModelFiles::shapes_of(const fs::path& folder, uint32_t character, uint32_t costume, bool damaged) const {
    const ModelShapes* for_all = nullptr;
    for (const ModelShapes& s : shapes) {
        if (s.character != character || !(folder.empty() || is_inside(s.file, folder))) continue;
        if (s.costume == costume && s.damaged == damaged) return &s;
        if (!s.costume && !for_all) for_all = &s;
    }
    return for_all;
}

Bytes read_first_game_shaders(const fs::path& modloader) {
    for (const fs::path& folder : {first_game_folder(modloader, "shaders"), modloader / "Shaders" / "RB1"}) {
        std::error_code error;
        for (const auto& entry : fs::directory_iterator(folder, error)) {
            if (lower(without_index(utf8(entry.path().filename()))) != "db_font_pad_ps3_s.zpak" || !is_own_file(entry.path(), folder)) continue;
            PackedFile packed = read_packed_file(entry.path());
            const auto part = std::ranges::find(packed.parts, "db_character_shader_x360.spr", &PackedFile::Part::name);
            // Its head has the sizes of what follows, and the game believes them.
            constexpr uint32_t kHead = 64, kKind = 0x53505233;  // SPR3
            uint64_t size = kHead;
            for (size_t at = 20; part != packed.parts.end() && at < 36; at += 4) size += read_u32(part->data, at);
            if (part == packed.parts.end() || read_u32(part->data, 0) != kKind || size > part->data.size()) throw std::runtime_error(utf8(entry.path().filename()) + " has no shaders of characters");
            return std::move(part->data);
        }
    }
    return {};
}

ModelFiles find_model_files(const fs::path& modloader, std::vector<Diagnostic>& diagnostics) {
    ModelFiles found;
    for (const fs::path& characters : folders_of(modloader, "Characters")) {
        if (is_link(characters)) continue;
        std::vector<fs::path> files;
        std::error_code error;
        for (fs::recursive_directory_iterator entry(characters, fs::directory_options::skip_permission_denied, error), end; !error && entry != end; entry.increment(error))
            files.push_back(entry->path());
        std::ranges::sort(files);
        for (const fs::path& file : files) {
            const std::string name = lower(utf8(file.filename())), kind = lower(utf8(file.extension()));
            const auto unused = kUnused.contains(name) ? kUnused.find(name) : kUnused.find(kind);
            if ((unused == kUnused.end() && kind != ".xv2face" && kind != ".xv2char" && kind != ".szface" && name != "sz_physics.json" && name != "tail_physics.json" && name != "costume_glow.json") || !is_own_file(file, characters)) continue;
            try {
                if (unused != kUnused.end()) throw std::runtime_error(unused->second);
                if (name == "costume_glow.json") {
                    const std::vector<ModelName> more = read_costume_glow(file);
                    found.without_glow.insert(found.without_glow.end(), more.begin(), more.end());
                    continue;
                }
                if (kind == ".json") {
                    const bool tail = name == "tail_physics.json";
                    ModelSwings swings{{.file = file, .character = form_of(file)}, {}};
                    SwingFile read = tail ? read_tail_physics(read_file(file)) : read_sz_physics(read_file(file));
                    for (const std::string& what : read.ignored) diagnostics.push_back({"model_file_in_part", utf8(file.lexically_relative(characters)), "not supported in it: " + what, file});
                    swings.chains = std::move(read.chains);
                    (tail ? found.tails : found.swinging).push_back(std::move(swings));
                    continue;
                }
                const ModelName model = name_of(file, kind == ".szface");
                if (kind == ".xv2char") found.models.push_back(model);
                else if (kind == ".szface") found.shapes.push_back({model, read_face_shapes(read_file(file))});
                else found.faces.push_back({model, read_face_poses(read_file(file))});
            } catch (const std::exception& e) {
                diagnostics.push_back({"model_file_ignored", utf8(file.lexically_relative(characters)), e.what(), file});
            }
        }
    }
    return found;
}

namespace {

// The three files of a model: _i, _s and _v.
struct Carrier {
    uint32_t character = 0, costume = 0;
    bool damaged = false;
    const AcceptedMod* mod = nullptr;    // none for the game's own
    std::array<fs::path*, 3> files{};    // in the mod
    std::array<uint32_t, 3> numbers{};   // in the game
    std::array<std::string, 3> names{};  // for the replacements of the game's
};
size_t place_of(Component component) { return component == Component::I ? 0 : component == Component::S ? 1 : 2; }

PackedFile::Part& part_of(PackedFile& packed, const char* ending) {
    const auto part = std::ranges::find_if(packed.parts, [&](const PackedFile::Part& p) { return lower(p.name).ends_with(ending); });
    if (part == packed.parts.end()) throw std::runtime_error(std::string("the model that it goes with has no ") + ending);
    return *part;
}

// A file with its size and time, to know whether it is still the one that was converted.
std::string stamp(const fs::path& file) {
    std::error_code error;
    const auto size = fs::file_size(file, error);
    return utf8(file) + ' ' + std::to_string(size) + ' ' + std::to_string(fs::last_write_time(file, error).time_since_epoch().count()) + '\n';
}

}  // namespace

void use_other_models(const ModelFiles& files, ModFolders& mods, std::string_view names, const std::function<Bytes(uint32_t number)>& read, const fs::path& cache, std::vector<Diagnostic>& diagnostics) {
    if (files.models.empty()) return;
    std::vector<Carrier> carriers;
    for (AcceptedMod& mod : mods.mods) {
        std::map<std::tuple<uint32_t, uint32_t, bool>, Carrier> own;  // by form, costume
        for (LocalArchive& archive : mod.archives.archives) {
            if (archive.name.kind != AssetKind::Model || !archive.name.costume) continue;
            Carrier& carrier = own[{archive.form, *archive.name.costume, archive.name.damaged}];
            carrier.character = archive.name.number, carrier.costume = *archive.name.costume, carrier.damaged = archive.name.damaged, carrier.mod = &mod;
            carrier.files[place_of(archive.name.component)] = &archive.path;
        }
        for (const auto& [key, carrier] : own) carriers.push_back(carrier);
    }
    std::map<std::tuple<uint32_t, uint32_t, bool>, Carrier> own;
    std::istringstream lines{std::string(names)};
    std::string line;
    for (uint32_t number = 0; std::getline(lines, line); ++number) {
        const auto name = parse_asset_name(line);
        if (!name || name->kind != AssetKind::Model || !name->costume) continue;
        Carrier& carrier = own[{name->number, *name->costume, name->damaged}];
        carrier.character = name->number, carrier.costume = *name->costume, carrier.damaged = name->damaged;
        carrier.numbers[place_of(name->component)] = number, carrier.names[place_of(name->component)] = game_name(line);
    }
    for (const auto& [key, carrier] : own) carriers.push_back(carrier);

    std::set<const ModelName*> used, of_mods;
    for (const Carrier& carrier : carriers) {
        const ModelName* model = nullptr;  // like the original: torn clothes without a file of their own are the whole ones
        for (const ModelName& m : files.models)
            if (m.character == carrier.character && m.costume == carrier.costume && (!m.damaged || carrier.damaged) && (!model || m.damaged) &&
                (carrier.mod ? is_inside(m.file, carrier.mod->folder) : !of_mods.contains(&m)))
                model = &m;
        if (!model) continue;
        used.insert(model);
        if (carrier.mod) of_mods.insert(model);
        const std::string shown = utf8(model->file.filename());
        try {
            const std::string own_name = std::to_string(carrier.character) + (carrier.damaged ? "_D_" : "_") + std::to_string(carrier.costume) + 'p';
            const fs::path folder = cache / (own_name + '_' + std::to_string(std::hash<std::string>{}(utf8(model->file))));
            std::array<fs::path, 3> converted;
            std::string version = "xv2-model-v1\n" + stamp(model->file);
            for (size_t n = 0; n < 3; ++n) {
                converted[n] = folder / (std::string("model_") + "isv"[n] + ".pak");
                if (carrier.mod && !carrier.files[n]) throw std::runtime_error("the model that it goes with is not complete");
            }
            // The files that the game would take without this one.
            std::array<fs::path, 3> sources;
            for (size_t n = 0; n < 3; ++n) {
                if (carrier.mod) sources[n] = *carrier.files[n];
                else if (const auto replaced = mods.replacements.find(carrier.names[n]); replaced != mods.replacements.end()) sources[n] = replaced->second.path;
                version += sources[n].empty() ? "the game's\n" : stamp(sources[n]);
            }
            const Bytes before = is_file(folder / "adapter.version") ? read_file(folder / "adapter.version") : Bytes();
            std::string lost;
            if (std::string_view(reinterpret_cast<const char*>(before.data()), before.size()).starts_with(version) && std::ranges::all_of(converted, [](const fs::path& file) { return is_file(file); })) {
                lost.assign(before.begin() + ptrdiff_t(version.size()), before.end());
            } else {
                std::array<PackedFile, 3> packed;
                for (size_t n = 0; n < 3; ++n) packed[n] = sources[n].empty() ? read_packed_data(read(carrier.numbers[n])) : read_packed_file(sources[n]);
                for (const std::string& text : convert_xv2_model(read_file(model->file), part_of(packed[1], ".spr").data, part_of(packed[0], ".ioram").data, part_of(packed[2], ".vram").data)) lost += "; " + text;
                packed[2].alignment = 0x1000;
                fs::create_directories(folder);
                const bool encrypted = ModFile(model->file).encrypted();  // a protected mod stays protected
                for (size_t n = 0; n < 3; ++n) write_cache_file(converted[n], pack(packed[n]), encrypted || (!sources[n].empty() && ModFile(sources[n]).encrypted()));
                const std::string text = version + lost;
                write_cache_file(folder / "adapter.version", Bytes(text.begin(), text.end()));
            }
            for (size_t n = 0; n < 3; ++n) {
                if (carrier.mod) *carrier.files[n] = converted[n];
                else mods.replacements[carrier.names[n]] = {shown, converted[n]};
            }
            diagnostics.push_back({"xv2_model_used", shown, "is costume " + std::to_string(carrier.costume) + (carrier.damaged ? ", torn," : "") + " of " + std::to_string(carrier.character) + ", drawn like the game's own" + lost, model->file});
        } catch (const std::exception& error) {
            diagnostics.push_back({"model_file_ignored", shown, error.what(), model->file});
        }
    }
    for (const ModelName& model : files.models)
        if (!used.contains(&model)) diagnostics.push_back({"model_file_ignored", utf8(model.file.filename()), "there is no model that it goes with", model.file});
}

}  // namespace rb2::modloader
