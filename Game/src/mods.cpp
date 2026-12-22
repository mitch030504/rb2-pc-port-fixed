#include "mods.h"

#include <mutex>
#include <utility>

#include <rex/filesystem/file_system_error.h>
#include <rex/filesystem/file_system_factory.h>
#include <rex/filesystem/stfs.h>
#include <rex/logging/log_category.h>

#include "../../PortNative/patched_archive.h"
#include "../../PortNative/paths.h"

namespace fs = std::filesystem;
namespace mods = rb2::modloader;
using namespace rex::filesystem;

namespace {

const char boot[] = {
#embed "../names/st_pack_boot_pt_x360.txt"
};
const char characters[] = {
#embed "../names/st_pack_battle_character_pt_x360.txt"
};
const char maps[] = {
#embed "../names/st_pack_battle_map_pt_x360.txt"
};
const char others[] = {
#embed "../names/st_pack_battle_others_pt_x360.txt"
};
const char progress[] = {
#embed "../names/st_pack_progress_pt_x360.txt"
};
const char sound[] = {
#embed "../names/st_pack_sound_pt_x360.txt"
};

class Reader final : public IFileReader {
public:
    explicit Reader(const mods::ArchivePatch& patch) : size_(patch.size), archive_(patch) {}
    rex::u64 GetSize() const override { return size_; }
    rex::Result<size_t> Read(std::span<rex::u8> buffer, rex::u64 offset) override {
        try {
            const std::lock_guard lock(mutex_);
            return archive_.read(buffer.data(), buffer.size(), offset);
        } catch (const std::exception& error) {
            return std::unexpected(BuildError(FileSystemError::kIO, error.what()));
        }
    }

private:
    const rex::u64 size_;
    std::mutex mutex_;
    mods::PatchedArchive archive_;
};

// The folder data\X360 with only the archives that mods change.
class Overlay final : public IFileSystemProvider {
public:
    std::map<std::string, mods::ArchivePatch> archives;  // by name

    rex::Result<FileStat> Stat(std::string_view path) override {
        const std::string wanted = mods::lower(std::string(path));
        if (wanted.empty() || wanted == "data" || wanted == "data\\x360") return folder(wanted.size() == 9 ? "X360" : wanted);
        if (const auto* archive = find(wanted)) return file(wanted.substr(wanted.rfind('\\') + 1), *archive);
        return missing(path);
    }
    rex::Result<std::vector<FileStat>> List(std::string_view path) override {
        const std::string wanted = mods::lower(std::string(path));
        if (wanted.empty()) return std::vector{folder("data")};
        if (wanted == "data") return std::vector{folder("X360")};
        if (wanted != "data\\x360") return missing(path);
        std::vector<FileStat> list;
        for (const auto& [name, archive] : archives) list.push_back(file(name, archive));
        return list;
    }
    rex::Result<std::unique_ptr<IFileReader>> Open(std::string_view path) override {
        if (const auto* archive = find(mods::lower(std::string(path)))) return std::make_unique<Reader>(*archive);
        return missing(path);
    }

private:
    const mods::ArchivePatch* find(const std::string& path) const {
        const std::string folder = "data\\x360\\";
        const auto found = path.starts_with(folder) ? archives.find(path.substr(folder.size())) : archives.end();
        return found == archives.end() ? nullptr : &found->second;
    }
    static std::unexpected<rex::Error> missing(std::string_view path) { return std::unexpected(BuildError(FileSystemError::kNotFound, std::string(path))); }
    static FileStat folder(const std::string& name) {
        FileStat stat;
        stat.name = name;
        stat.attributes = FileAttributes::kDirectory;
        return stat;
    }
    static FileStat file(const std::string& name, const mods::ArchivePatch& archive) {
        FileStat stat;
        stat.name = name;
        stat.attributes = FileAttributes::kReadOnly;
        stat.size = archive.size;
        return stat;
    }
};

// Where an archive is: in the game's folder or in its disc image.
mods::FileRange locate(const fs::path& game, const std::string& name) {
    if (fs::is_directory(game)) {
        const fs::path file = game / "data" / "X360" / name;
        return {file, 0, fs::file_size(file)};
    }
    const auto image = REX_INTERFACE(IFileSystemFactory)->OpenContainer(game);
    const auto* file = image ? (*image)->Find("data\\X360\\" + name) : nullptr;
    if (!file || (*image)->GetType() != ContainerType::kGDFX || file->extents.size() != 1) throw std::runtime_error("mods need the game as a folder or a disc image");
    return {game, file->extents[0].offset, file->extents[0].length};
}

}  // namespace

std::shared_ptr<IFileSystemProvider> FindMods(const fs::path& game, const fs::path& modloader) {
    const auto found = mods::scan_mod_folders(modloader);
    for (const auto& d : found.diagnostics) REXLOG_INFO("mods: {} {}: {}", d.status, d.mod, d.message);
    if (found.replacements.empty()) return nullptr;

    auto overlay = std::make_shared<Overlay>();
    const std::pair<const char*, std::string_view> archives[] = {
        {"boot", {boot, sizeof boot}},     {"battle_character", {characters, sizeof characters}}, {"battle_map", {maps, sizeof maps}},
        {"battle_others", {others, sizeof others}}, {"progress", {progress, sizeof progress}},    {"sound", {sound, sizeof sound}}};
    for (const auto& [name, names] : archives) {
        const std::string file = std::string("st_pack_") + name + "_pt_x360.afs";
        try {
            auto patch = mods::patch_archive(locate(game, file), std::string(names), found.replacements);
            if (patch.replaced == 0) continue;
            REXLOG_INFO("mods: {} files of {} come from mods", patch.replaced, file);
            overlay->archives[file] = std::move(patch);
        } catch (const std::exception& error) {
            REXLOG_WARN("mods: {} stays as it is: {}", file, error.what());
        }
    }
    return overlay->archives.empty() ? nullptr : overlay;
}
