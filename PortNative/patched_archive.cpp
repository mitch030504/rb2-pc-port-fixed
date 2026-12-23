#include "patched_archive.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>

#include "asset_name.h"
#include "paths.h"

namespace rb2::modloader {
namespace {

uint64_t whole_sectors(uint64_t size) { return (size + 2047) / 2048 * 2048; }

uint32_t little(const uint8_t* at) { return at[0] | at[1] << 8 | at[2] << 16 | uint32_t(at[3]) << 24; }
void set_little(uint8_t* at, uint32_t value) {
    for (int i = 0; i < 4; ++i) at[i] = uint8_t(value >> 8 * i);
}

void read_all(std::ifstream& file, const std::filesystem::path& path, uint8_t* out, size_t count, uint64_t position) {
    file.clear();
    file.seekg(std::streamoff(position));
    if (!file.read(reinterpret_cast<char*>(out), std::streamsize(count))) throw std::runtime_error("cannot read " + utf8(path));
}

// Mods can have the unpacked .pak where the game has a .zpak.
std::string without_extension(const std::string& name) { return name.substr(0, name.rfind('.')); }

std::string number_prefix(const std::string& name) {
    const size_t digits = std::min(name.find_first_not_of("0123456789"), name.size());
    return digits && name.compare(digits, 2, "__") == 0 ? name.substr(0, digits) : "";
}

}  // namespace

ArchivePatch patch_archive(const FileRange& archive, const std::string& names, const std::map<std::string, Replacement>& replacements,
                           const std::map<uint32_t, std::filesystem::path>& by_number, const std::vector<std::filesystem::path>& added) {
    const auto wrong = [&] { return std::runtime_error(utf8(archive.file) + " is not the archive of this game"); };
    ArchivePatch patch;
    std::ifstream file(archive.file, std::ios::binary);
    uint8_t head[8];
    read_all(file, archive.file, head, sizeof head, archive.start);
    const uint32_t count = little(head + 4);
    if (std::memcmp(head, "AFS", 4) != 0 || count == 0 || count != uint32_t(std::ranges::count(names, '\n'))) throw wrong();
    patch.table.resize(8 + (size_t(count) + 1) * 8);  // one more than there are files: the list of cut off names behind them
    read_all(file, archive.file, patch.table.data(), patch.table.size(), archive.start);

    uint64_t from = 0;  // what is in the original before this has its place
    const auto add = [&](const std::filesystem::path& source, uint64_t start, uint64_t size) {
        if (size == 0) return;
        patch.parts[patch.size] = {source, start, size};
        patch.size += size;
    };

    std::map<std::string, const Replacement*> by_name;
    for (const auto& [name, replacement] : replacements) by_name[without_extension(name)] = &replacement;

    size_t line = 0;
    uint64_t next = little(&patch.table[8]);
    if (next < patch.table.size()) throw wrong();
    for (uint32_t index = 0; index < count; ++index) {
        uint8_t* const entry = &patch.table[8 + size_t(index) * 8];
        const uint64_t position = little(entry);
        if (position != next) throw wrong();
        next = position + whole_sectors(little(entry + 4));
        set_little(entry, uint32_t(patch.size + (position - from)));

        const size_t end = names.find('\n', line);
        const auto found = by_name.find(without_extension(game_name(names.substr(line, end - line))));
        line = end + 1;
        const auto numbered = by_number.find(index);
        if (numbered == by_number.end() && found == by_name.end()) continue;
        const auto& path = numbered != by_number.end() ? numbered->second : found->second->path;
        const std::string prefix = numbered != by_number.end() ? "" : number_prefix(utf8(path.filename()));
        if (!prefix.empty() && std::stoull("0" + prefix.substr(0, 9)) != index) continue;

        const uint64_t size = std::filesystem::file_size(path);
        add(archive.file, archive.start + from, position - from);
        add(path, 0, size);
        patch.size = whole_sectors(patch.size);
        set_little(entry + 4, uint32_t(size));
        ++patch.replaced;
        from = next;
    }
    if (uint8_t* const list = &patch.table[8 + size_t(count) * 8]; little(list) == next) set_little(list, uint32_t(patch.size + (next - from)));
    if (from < archive.size) add(archive.file, archive.start + from, archive.size - from);
    for (const auto& path : added) {
        patch.size = whole_sectors(patch.size);
        const uint64_t size = std::filesystem::file_size(path);
        patch.added.push_back({patch.size, size});
        add(path, 0, size);
    }
    if (patch.size > UINT32_MAX) throw std::runtime_error("the mods are too big: together with the game's files they can be 4 GB");
    return patch;
}

std::vector<uint8_t> read_archived_file(const FileRange& archive, uint32_t number) {
    std::ifstream file(archive.file, std::ios::binary);
    uint8_t entry[8];
    read_all(file, archive.file, entry, sizeof entry, archive.start);
    if (std::memcmp(entry, "AFS", 4) != 0 || number >= little(entry + 4)) throw std::runtime_error(utf8(archive.file) + " is not the archive of this game");
    read_all(file, archive.file, entry, sizeof entry, archive.start + 8 + uint64_t(number) * 8);
    if (uint64_t(little(entry)) + little(entry + 4) > archive.size) throw std::runtime_error(utf8(archive.file) + " is damaged");
    std::vector<uint8_t> data(little(entry + 4));
    read_all(file, archive.file, data.data(), data.size(), archive.start + little(entry));
    return data;
}

PatchedArchive::PatchedArchive(const ArchivePatch& patch) : patch_(patch) {}

size_t PatchedArchive::read(uint8_t* out, size_t count, uint64_t position) {
    if (position >= patch_.size) return 0;
    count = size_t(std::min<uint64_t>(count, patch_.size - position));
    std::memset(out, 0, count);  // the space between files

    // Copies what [from, from + size) and the wanted range have in common.
    const auto overlap = [&](uint64_t from, uint64_t size, auto&& copy) {
        const uint64_t start = std::max(from, position), end = std::min(from + size, position + count);
        if (start < end) copy(out + (start - position), size_t(end - start), start - from);
    };
    auto part = patch_.parts.upper_bound(position);
    if (part != patch_.parts.begin()) --part;
    for (; part != patch_.parts.end() && part->first < position + count; ++part)
        overlap(part->first, part->second.size, [&](uint8_t* to, size_t size, uint64_t at) {
            const auto& [path, start, whole] = part->second;
            if (path != open_path_) open_ = std::ifstream(path, std::ios::binary), open_path_ = path;
            read_all(open_, path, to, size, start + at);
        });
    overlap(0, patch_.table.size(), [&](uint8_t* to, size_t size, uint64_t at) { std::memcpy(to, patch_.table.data() + at, size); });
    return count;
}

}  // namespace rb2::modloader
