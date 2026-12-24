#include "model_files.h"

#include <algorithm>
#include <charconv>
#include <iterator>
#include <map>
#include <tuple>

#include "asset_name.h"
#include "mod_file.h"
#include "paths.h"

namespace rb2::modloader {
namespace {

namespace fs = std::filesystem;

// The kinds that this port does not use, and why.
const std::map<std::string, std::string> kUnused = {
    {".xv2char", "a model from Xenoverse 2; this port shows the mod's normal model instead"},
    {".szchar", "a model from Sparking! ZERO, which needs that game's compiled shaders; this port shows the mod's normal model instead"},
    {".szshade", "the look of a model from Sparking! ZERO, which needs that game's compiled shaders"},
    {".szface", "the moving face of a model from Sparking! ZERO is not supported"},
    {".xv2anim", "animations from Xenoverse 2 are not supported"},
    {".xv2pack", "effects from Xenoverse 2, which need that game's compiled shaders"},
    {".utfur", "fur of a model from Ultimate Tenkaichi is not supported"},
    {"costume_glow.json", "models from other games have no glow in this port"},
    {"tail_physics.json", "moving tails are not supported"},
    {"sz_physics.json", "moving hair and clothes from Sparking! ZERO are not supported"},
};

Bytes read_file(const fs::path& path) {
    std::istringstream stream = open_mod_file(path);
    return {std::istreambuf_iterator<char>(stream), {}};
}

// chara_304_1p, chara_304_D_1p
ModelFace name_of(const std::string& stem) {
    ModelFace out;
    const auto number = [](std::string_view text, uint32_t& value) {
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
        return error == std::errc() && end == text.data() + text.size();
    };
    const std::string name = lower(stem);
    const size_t last = name.rfind('_');
    out.damaged = name.size() > 11 && name.compare(9, 3, "_d_") == 0;
    if (!name.starts_with("chara_") || last != (out.damaged ? 11u : 9u) || !name.ends_with('p') || !number(name.substr(6, 3), out.character) ||
        !number(name.substr(last + 1, name.size() - last - 2), out.costume))
        throw std::runtime_error("its name does not say which model it is for, as chara_304_1p does");
    return out;
}

}  // namespace

const ModelFace* ModelFiles::face(const fs::path& folder, uint32_t character, uint32_t costume, bool damaged) const {
    const ModelFace* best = nullptr;
    // The own costume first, then the lowest number; the same clothes first, then whole ones.
    const auto rank = [&](const ModelFace& f) { return std::tuple(f.costume != costume, f.damaged && !damaged, f.damaged != damaged, f.costume); };
    for (const ModelFace& f : faces)
        if (f.character == character && (folder.empty() || is_inside(f.file, folder)) && (!best || rank(f) < rank(*best))) best = &f;
    return best;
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
            if ((unused == kUnused.end() && kind != ".xv2face") || !is_own_file(file, characters)) continue;
            try {
                if (unused != kUnused.end()) throw std::runtime_error(unused->second);
                ModelFace face = name_of(utf8(file.stem()));
                face.file = file, face.poses = read_face_poses(read_file(file));
                found.faces.push_back(std::move(face));
            } catch (const std::exception& e) {
                diagnostics.push_back({"model_file_ignored", utf8(file.lexically_relative(characters)), e.what(), file});
            }
        }
    }
    return found;
}

}  // namespace rb2::modloader
