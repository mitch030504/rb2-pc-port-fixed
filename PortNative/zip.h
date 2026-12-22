// Reads ZIP files: stored and Deflate entries, ZIP64, no encryption, one disk.
// Every failure is a std::runtime_error with the text the game writes to its log.
#pragma once
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rb2::zip {

struct Entry {
    std::string name;  // as in the archive, UTF-8
    uint16_t method = 0, flags = 0;
    uint32_t crc = 0;
    uint64_t packed_size = 0, size = 0, header_offset = 0;
    bool is_directory = false;
};

class Archive {
public:
    explicit Archive(const std::filesystem::path& path);
    const std::vector<Entry>& entries() const { return entries_; }
    const Entry* find(std::string_view name) const;  // the first entry with this name
    std::string read(const Entry& entry);            // at most 1 GB
    void extract(const Entry& entry, const std::filesystem::path& target);  // removes a half-written file

private:
    std::string bytes(uint64_t offset, uint64_t size, const char* error);
    uint64_t data_offset(const Entry& entry);
    void read_directory();

    std::ifstream file_;
    uint64_t file_size_ = 0;
    std::vector<Entry> entries_;
};

// The entry's name as a relative path, or nothing when it could leave the target folder or is not
// a name Windows can store (also refused on Linux, so a mod works on both or on neither).
std::optional<std::filesystem::path> safe_path(std::string_view name);

uint32_t crc32(std::string_view data, uint32_t crc = 0);
std::string inflate(std::string_view data, uint64_t size);  // raw Deflate, exactly `size` bytes

}  // namespace rb2::zip
