#include "picture.h"

#include <algorithm>
#include <array>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>

#include "asset_name.h"
#include "mod_file.h"
#include "paths.h"

#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_MAX_DIMENSIONS 4096
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "third_party/stb/stb_image.h"

namespace rb2::modloader {
namespace {

constexpr std::array kEndings{".png", ".jpg", ".jpeg"};

std::string read_all(const std::filesystem::path& path) {
    std::istringstream in = open_mod_file(path);
    return {std::istreambuf_iterator<char>(in), {}};
}

const stbi_uc* bytes(const std::string& file) { return reinterpret_cast<const stbi_uc*>(file.data()); }

[[noreturn]] void fail() { throw std::runtime_error("not a PNG or JPG picture that the game can read"); }

}  // namespace

bool is_picture(const std::filesystem::path& path) { return std::ranges::find(kEndings, lower(utf8(path.extension()))) != kEndings.end(); }

std::map<std::string, std::filesystem::path> pictures_in(const std::filesystem::path& folder, const std::filesystem::path& root) {
    std::map<std::string, std::filesystem::path> found;
    std::error_code error;
    for (std::filesystem::recursive_directory_iterator at(folder, error), end; !error && at != end; at.increment(error)) {
        if (!is_picture(at->path()) || !is_own_file(at->path(), root)) continue;
        const auto [place, is_new] = found.try_emplace(lower(utf8(at->path().stem())), at->path());
        if (!is_new) place->second = std::min(place->second, at->path());  // the same one on every computer
    }
    return found;
}

std::filesystem::path find_picture(const std::filesystem::path& folder, std::string_view name, const std::filesystem::path& root) {
    for (const char* const ending : kEndings)
        if (const auto file = folder / from_utf8(std::string(name) + ending); is_own_file(file, root)) return file;
    return {};
}

std::pair<uint32_t, uint32_t> picture_size(const std::filesystem::path& path) {
    const std::string file = read_all(path);
    int wide = 0, high = 0, channels = 0;
    if (!stbi_info_from_memory(bytes(file), int(file.size()), &wide, &high, &channels)) fail();
    return {uint32_t(wide), uint32_t(high)};
}

Bytes read_picture(const std::filesystem::path& path, uint32_t width, uint32_t height) {
    const std::string file = read_all(path);
    int across = 0, down = 0, channels = 0;
    const std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> pixels(stbi_load_from_memory(bytes(file), int(file.size()), &across, &down, &channels, 4), stbi_image_free);
    if (!pixels) fail();
    const uint32_t wide = uint32_t(across), high = uint32_t(down);
    Bytes picture(size_t(width) * height * 4);
    for (uint32_t i = 0; i < width * height; ++i) {
        const uint32_t left = i % width * wide / width, top = i / width * high / height;
        const uint32_t right = std::max(left + 1, (i % width + 1) * wide / width), bottom = std::max(top + 1, (i / width + 1) * high / height);
        uint32_t sum[4]{};
        for (uint32_t y = top; y < bottom; ++y)
            for (uint32_t x = left; x < right; ++x) {
                const stbi_uc* const at = pixels.get() + (size_t(y) * wide + x) * 4;
                sum[0] += at[3];
                for (uint32_t c = 0; c < 3; ++c) sum[c + 1] += at[c] * at[3];
            }
        if (!sum[0]) continue;
        picture[i * 4] = uint8_t(sum[0] / ((right - left) * (bottom - top)));
        for (uint32_t c = 1; c < 4; ++c) picture[i * 4 + c] = uint8_t(sum[c] / sum[0]);
    }
    return picture;
}

}  // namespace rb2::modloader
