#include "rb2mod_install.h"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>

#include "mod_file.h"
#include "paths.h"
#include "zip.h"

namespace rb2::modloader {
namespace {

namespace fs = std::filesystem;
using Error = std::runtime_error;

constexpr const char* kMarker = "rb2mod_cache.txt";
constexpr const char* kStaging = ".unpacking";
constexpr const char* kManifest = "rb2mod.json";
constexpr uint64_t kMaxUnpacked = 16ull << 30;
constexpr const char* kPrograms[] = {".exe", ".dll", ".asi", ".bat", ".cmd", ".com", ".scr", ".ps1", ".vbs",
                                     ".js",  ".msi", ".lnk", ".sys", ".cpl", ".hta", ".jar", ".reg"};

class Log {
public:
    explicit Log(const fs::path& path) : out_(path) {}

    void write(const std::string& status, const std::string& mod, const std::string& message) {
        std::time_t now = std::time(nullptr);
        std::tm local{};
#ifdef _WIN32
        localtime_s(&local, &now);
#else
        localtime_r(&now, &local);
#endif
        out_ << std::setfill('0') << std::setw(6) << ++number_ << ' ' << std::put_time(&local, "%Y-%m-%d %H:%M:%S")
             << " status=" << one_line(status);
        if (!mod.empty()) out_ << " mod=" << one_line(mod);
        if (!message.empty()) out_ << " message=\"" << one_line(message) << '"';
        out_ << std::endl;
    }

private:
    static std::string one_line(std::string text) {
        for (char& c : text) c = c == '\t' || c == '\n' || c == '\r' ? ' ' : c;
        return text;
    }

    std::ofstream out_;
    int number_ = 0;
};

void sort_by_name(std::vector<fs::path>& paths) {
    std::ranges::sort(paths, {}, [](const fs::path& path) { return lower(utf8(path.filename())); });
}

std::vector<fs::path> folders_in(const fs::path& parent) {
    std::vector<fs::path> found;
    std::error_code error;
    for (fs::directory_iterator it(parent, error), end; !error && it != end; it.increment(error)) {
        std::error_code ignored;
        if (it->is_directory(ignored)) found.push_back(it->path());
    }
    sort_by_name(found);
    return found;
}

std::vector<fs::path> find_mods(const fs::path& modloader) {
    std::vector<fs::path> all;
    for (const fs::path& folder : {modloader, modloader / "Mods"}) {
        std::vector<fs::path> found;
        std::error_code error;
        for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
            std::error_code ignored;
            if (it->is_regular_file(ignored) && lower(utf8(it->path().extension())) == ".rb2mod") found.push_back(it->path());
        }
        sort_by_name(found);
        all.insert(all.end(), found.begin(), found.end());
    }
    return all;
}

// The name of a mod's cache folder: its file name with only plain characters.
std::string cache_name(const fs::path& mod) {
    std::string name = utf8(mod.stem());
    for (char& c : name) {
        bool letter_or_digit = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
        if (!letter_or_digit && std::string_view(" ()-._").find(c) == std::string_view::npos) c = '_';
    }
    name.erase(name.find_last_not_of(". ") + 1);
    if (name.empty()) return "mod";
    if (name[0] == '.') name[0] = '_';
    return name;
}

// Text of the marker file. A copy is up to date when its marker says the same as this.
std::optional<std::string> marker_text(const fs::path& mod) {
    std::error_code error;
    uint64_t size = fs::file_size(mod, error);
    if (error) return std::nullopt;
    auto changed = fs::last_write_time(mod, error);
    if (error) return std::nullopt;
    // In the unit of Windows: 100 ns since 1601.
    using Ticks = std::chrono::duration<int64_t, std::ratio<1, 10'000'000>>;
    auto since_1970 = std::chrono::duration_cast<Ticks>(std::chrono::clock_cast<std::chrono::system_clock>(changed).time_since_epoch());
    return "rb2mod-cache 1\nsize " + std::to_string(size) + "\ntime " + std::to_string(since_1970.count() + 116444736000000000) +
           "\nsource " + utf8(mod) + "\n";
}

bool has_marker(const fs::path& folder, const std::string& text) {
    std::ifstream in(folder / kMarker, std::ios::binary);
    return in && std::string(std::istreambuf_iterator<char>(in), {}) == text;
}

struct Unpacked {
    size_t files = 0;
    uint64_t bytes = 0;
};

// Unpacks into a staging folder first, so a failure never leaves half a mod behind.
Unpacked unpack(const fs::path& mod, const fs::path& target, const std::string& marker, Log& log) {
    const std::string name = utf8(target.filename());
    if (is_protected(mod) && !ModFile(mod))
        throw Error(has_key() ? "this protected .rb2mod could not be opened (damaged file)"
                              : std::string("protected .rb2mod files need \"") + kOriginalProgram + "\" of the original port in the Modloader folder");
    zip::Archive archive(mod);
    const zip::Entry* manifest = archive.find(kManifest);
    if (!manifest) throw Error("rb2mod.json is missing (not a .rb2mod)");
    try {
        if (archive.read(*manifest).find("\"rb2mod\"") == std::string::npos) throw Error("format is not \"rb2mod\"");
    } catch (const Error& error) {
        throw Error(std::string(kManifest) + ": " + error.what());
    }

    struct File { const zip::Entry* entry; fs::path path; };
    std::vector<File> files;
    size_t ignored = 0, used = 0;
    Unpacked result;
    for (const zip::Entry& entry : archive.entries()) {
        if (entry.is_directory) continue;
        auto path = zip::safe_path(entry.name);
        if (!path) throw Error("unsafe file name in the archive: " + entry.name);
        bool content = entry.name.starts_with("Maps/") ||
                       (entry.name.starts_with("Characters/") && entry.name.find('/', 11) != std::string::npos);
        if (!content && entry.name != kManifest && entry.name != "preview.png") {
            ignored++;
            continue;
        }
        if (std::ranges::find(kPrograms, lower(utf8(path->extension()))) != std::end(kPrograms)) {
            log.write("rb2mod_file_skipped", name, "programs are never unpacked: " + entry.name);
            continue;
        }
        if ((result.bytes += entry.size) > kMaxUnpacked) throw Error("more than 16 GB once unpacked");
        used += content;
        files.push_back({&entry, *path});
    }
    if (!used) throw Error("no character package or maps inside (Characters/<folder>/... or Maps/...)");
    if (ignored) log.write("rb2mod_files_ignored", name, std::to_string(ignored) + " file(s) outside Characters/ and Maps/ are not used by the game");

    const fs::path staging = target.parent_path() / kStaging;
    std::error_code error;
    fs::remove_all(staging, error);
    try {
        for (const File& file : files) {
            const fs::path path = staging / file.path;
            fs::create_directories(path.parent_path(), error);
            if (error) throw Error("could not create " + utf8(path.parent_path()));
            try {
                archive.extract(*file.entry, path);
            } catch (const Error& failure) {
                std::string text = file.entry->name + ": " + failure.what();
#ifdef _WIN32
                if (path.native().size() >= MAX_PATH)
                    text += " (the path is " + std::to_string(path.native().size()) +
                            " characters; Windows allows 259 unless long paths are on: move the game to a shorter folder or give the .rb2mod a shorter name)";
#endif
                throw Error(text);
            }
        }
        std::ofstream out(staging / kMarker, std::ios::binary);
        out << marker;
        out.close();
        if (!out) throw Error(std::string("could not write ") + kMarker);
        if (fs::remove_all(target, error); error) throw Error("could not replace the old unpacked copy (is the game open twice?)");
        if (fs::rename(staging, target, error); error) throw Error("could not move the unpacked copy into " + utf8(target));
    } catch (...) {
        fs::remove_all(staging, error);
        throw;
    }
    result.files = files.size();
    return result;
}

void remove_old_copies(const fs::path& cache, const std::set<std::string>& in_use, InstallCounts& counts, Log& log) {
    for (const fs::path& folder : folders_in(cache)) {
        const std::string name = utf8(folder.filename());
        std::error_code error;
        if (is_link(folder)) {
            log.write("rb2mod_cache_ignored", name, "links are neither loaded nor removed");
        } else if (lower(name).ends_with(kStaging)) {
            fs::remove_all(folder, error);
        } else if (in_use.contains(lower(name))) {
            continue;
        } else if (!fs::is_regular_file(folder / kMarker, error)) {
            log.write("rb2mod_cache_ignored", name, "folder was not made by the game; it is left alone and not loaded");
        } else if (fs::remove_all(folder, error); error) {
            log.write("rb2mod_cache_locked", name, "could not remove the copy of a .rb2mod that is gone");
        } else {
            counts.removed++;
            log.write("rb2mod_cache_removed", name, "its .rb2mod is gone; unpacked copy removed");
        }
    }
}

// The number in front of "300_Name".
std::optional<int> character_id(const std::string& folder) {
    if (folder.size() < 4 || folder[3] != '_' || !std::all_of(folder.begin(), folder.begin() + 3, [](char c) { return c >= '0' && c <= '9'; }))
        return std::nullopt;
    return std::stoi(folder.substr(0, 3));
}

}  // namespace

std::vector<Package> find_packages(const fs::path& modloader) {
    std::map<std::string, std::string> by_name;  // lower-case folder name -> who has it
    std::map<int, std::string> by_id;
    std::vector<Package> packages;

    auto claim = [&](const std::string& name, const std::string& owner) {
        by_name.try_emplace(lower(name), owner);
        if (auto id = character_id(name)) by_id.try_emplace(*id, owner);
    };
    auto add = [&](const fs::path& folder, const std::string& mod, const std::string& owner_prefix, const std::string& owner_suffix) {
        if (is_link(folder)) return;
        Package package{folder, utf8(folder.filename()), mod, ""};
        auto id = character_id(package.name);
        if (auto same = by_name.find(lower(package.name)); same != by_name.end())
            package.replaced_by = same->second + " has the same folder name";
        else if (id && by_id.contains(*id))
            package.replaced_by = by_id[*id] + " has the same ID " + package.name.substr(0, 3);
        else
            claim(package.name, owner_prefix + package.name + owner_suffix);
        packages.push_back(std::move(package));
    };

    for (const fs::path& folder : folders_in(modloader / "Characters")) {
        const std::string name = utf8(folder.filename());
        claim(name, "installed folder " + name);
    }
    for (const fs::path& folder : folders_in(modloader.parent_path() / "content" / "rb1" / "characters"))
        add(folder, "RB1", "Raging Blast 1 character ", "");
    for (const fs::path& mod : folders_in(modloader / "Cache" / "Rb2Mods")) {
        std::error_code error;
        const std::string name = utf8(mod.filename());
        if (is_link(mod) || name.starts_with('.') || !fs::is_regular_file(mod / kMarker, error) || is_link(mod / "Characters")) continue;
        for (const fs::path& folder : folders_in(mod / "Characters")) add(folder, name, "folder ", " of " + name + ".rb2mod");
    }
    return packages;
}

InstallCounts install_rb2mods(const fs::path& modloader) {
    InstallCounts counts;
    const fs::path cache = modloader / "Cache" / "Rb2Mods", logs = modloader / "Cache" / "Logs";
    std::error_code error;
    fs::create_directories(modloader / "Mods", error);
    const std::vector<fs::path> mods = find_mods(modloader);
    if (mods.empty() && !fs::exists(cache, error)) {  // no mods and never had any: no log
        for (const Package& package : find_packages(modloader)) counts.rb1_characters += package.replaced_by.empty();
        return counts;
    }
    fs::create_directories(logs, error);
    fs::create_directories(cache, error);
    Log log(logs / "rb2mod.log");
    log.write("startup", "", std::to_string(mods.size()) + " .rb2mod file(s) in Modloader and Modloader/Mods");

    std::set<std::string> names, in_use;
    for (const fs::path& mod : mods) {
        counts.mods++;
        const std::string name = cache_name(mod), file = utf8(mod.filename());
        if (!names.insert(lower(name)).second) {
            counts.rejected++;
            log.write("rb2mod_same_name", name, file + ": another .rb2mod already has this name; rename one of them");
            continue;
        }
        const auto marker = marker_text(mod);
        if (!marker) {
            counts.rejected++;
            log.write("rb2mod_rejected", name, file + ": could not read the file");
            continue;
        }
        const fs::path target = cache / name;
        const bool readable = !is_protected(mod) || find_key(modloader);
        if (readable && !is_link(target) && has_marker(target, *marker)) {
            counts.reused++;
            in_use.insert(lower(name));
            log.write("rb2mod_ready", name, file + ": unpacked copy is up to date");
            continue;
        }
        try {
            const Unpacked done = unpack(mod, target, *marker, log);
            counts.unpacked++;
            in_use.insert(lower(name));
            log.write("rb2mod_unpacked", name, file + ": " + std::to_string(done.files) + " file(s), " + std::to_string(done.bytes) + " bytes");
        } catch (const std::exception& failure) {  // also bad_alloc and names the system refuses
            counts.rejected++;
            log.write("rb2mod_rejected", name, file + ": " + failure.what());
        }
    }
    remove_old_copies(cache, in_use, counts, log);

    for (const Package& package : find_packages(modloader)) {
        const bool rb1 = package.mod == "RB1";
        if (package.replaced_by.empty()) {
            if (rb1) {
                counts.rb1_characters++;
                continue;
            }
            counts.packages++;
            log.write("rb2mod_package", package.mod, package.name + " is loaded");
        } else if (rb1) {
            log.write("rb1_character_replaced", package.name, "not loaded: " + package.replaced_by);
        } else {
            counts.replaced++;
            log.write("rb2mod_package_replaced", package.mod, package.name + " is not loaded: " + package.replaced_by + " (the installed copy wins)");
        }
    }
    auto count = [](const char* name, size_t value) { return name + std::to_string(value); };
    log.write("summary", "", count("mods=", counts.mods) + count(" unpacked=", counts.unpacked) + count(" reused=", counts.reused) +
              count(" rejected=", counts.rejected) + count(" removed=", counts.removed) + count(" packages=", counts.packages) +
              count(" rb1_characters=", counts.rb1_characters) + count(" replaced=", counts.replaced));
    return counts;
}

}  // namespace rb2::modloader
