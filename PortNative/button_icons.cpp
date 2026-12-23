#include "button_icons.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace rb2::modloader {
namespace {

constexpr uint32_t kIcon = 64, kIconBytes = 0x4000;
constexpr uint8_t kDxt5 = 0x18, kPlain = 0;  // how the pixels are kept
constexpr uint32_t kNotTiled = 0x80;

uint32_t big(const uint8_t* at) { return uint32_t(at[0]) << 24 | at[1] << 16 | at[2] << 8 | at[3]; }
uint32_t big16(const uint8_t* at) { return uint32_t(at[0]) << 8 | at[1]; }

// Calls use(name, head) for each texture. The head has 48 bytes: flags, place and size of the pixels, width, height, and at 32 how they are kept.
template <typename Use>
void for_textures(std::span<uint8_t> package, Use&& use) {
    if (package.size() < 64 || std::memcmp(package.data(), "SPR3", 4) != 0) return;
    // After 64 bytes: kinds of things, names, a list of all things and their data.
    const uint64_t names = 64 + uint64_t(big(&package[20])), list = names + big(&package[24]), data = list + big(&package[28]);
    if (data > package.size()) return;
    for (uint64_t at = list; at + 32 <= data; at += 32) {
        const uint64_t name = names + big(&package[at + 8]), head = data + big(&package[at + 12]);
        if (std::memcmp(&package[at], "TX2D", 4) != 0 || name >= list || head + 48 > package.size()) continue;
        const auto* const text = reinterpret_cast<const char*>(&package[name]);
        use(std::string_view(text, strnlen(text, list - name)), &package[head]);
    }
}

// The word for the button in a name like 02_sys_maru_360.png; empty when it is no button, or already PlayStation's.
std::string_view button_in(std::string_view name) {
    if (name.contains("PS3")) return {};
    if (name.starts_with("ico_all_button")) return "all";
    name = name.substr(0, name.rfind('.'));
    while (!name.empty()) {
        const size_t end = name.find('_');
        const auto word = name.substr(0, end);
        if (word == "bats") return "batsu";
        for (const std::string_view button : {"maru", "sikaku", "sankaku", "batsu", "l1", "l2", "r1", "r2"})
            if (word == button) return button;
        name = end == name.npos ? "" : name.substr(end + 1);
    }
    return {};
}

// DXT5, row by row. A row of blocks takes 512 bytes at least.
Bytes decode(const uint8_t* pixels) {
    Bytes out(kIconBytes);
    for (uint32_t block = 0; block < 16 * 16; ++block) {
        uint8_t in[16];
        for (uint32_t i = 0; i < 16; ++i) in[i] = pixels[block / 16 * 512 + block % 16 * 16 + (i ^ 1)];
        int alpha[8]{in[0], in[1]}, color[4][3];
        for (int i = 1; i < 7; ++i) alpha[i + 1] = in[0] > in[1] ? ((7 - i) * in[0] + i * in[1]) / 7 : i < 5 ? ((5 - i) * in[0] + i * in[1]) / 5 : i == 5 ? 0 : 255;
        for (int i = 0; i < 2; ++i) {
            const int packed = in[8 + 2 * i] | in[9 + 2 * i] << 8;
            color[i][0] = (packed >> 11) * 255 / 31, color[i][1] = (packed >> 5 & 63) * 255 / 63, color[i][2] = (packed & 31) * 255 / 31;
        }
        for (int i = 0; i < 3; ++i) color[2][i] = (2 * color[0][i] + color[1][i]) / 3, color[3][i] = (color[0][i] + 2 * color[1][i]) / 3;
        uint64_t alphas = 0;
        for (int i = 7; i >= 2; --i) alphas = alphas << 8 | in[i];
        for (uint32_t i = 0; i < 16; ++i) {
            uint8_t* const to = &out[((block / 16 * 4 + i / 4) * kIcon + block % 16 * 4 + i % 4) * 4];
            to[0] = uint8_t(alpha[alphas >> 3 * i & 7]);
            for (int c = 0; c < 3; ++c) to[1 + c] = uint8_t(color[in[12 + i / 4] >> 2 * (i % 4) & 3][c]);
        }
    }
    return out;
}

// Puts an icon into a picture as a square of `size` pixels, each the average of what it covers.
void put(const Bytes& icon, uint8_t* picture, uint32_t row_bytes, uint32_t left, uint32_t top, uint32_t size) {
    for (uint32_t y = 0; y < size; ++y)
        for (uint32_t x = 0; x < size; ++x) {
            uint32_t sum[4]{}, count = 0;
            for (uint32_t v = y * kIcon / size; v < std::max((y + 1) * kIcon / size, y * kIcon / size + 1); ++v)
                for (uint32_t u = x * kIcon / size; u < std::max((x + 1) * kIcon / size, x * kIcon / size + 1); ++u, ++count) {
                    const uint8_t* const from = &icon[(v * kIcon + u) * 4];
                    sum[0] += from[0];
                    for (int c = 1; c < 4; ++c) sum[c] += from[c] * from[0];
                }
            if (!sum[0]) continue;
            uint8_t* const to = picture + (top + y) * row_bytes + (left + x) * 4;
            to[0] = uint8_t(sum[0] / count);
            for (int c = 1; c < 4; ++c) to[c] = uint8_t(sum[c] / sum[0]);
        }
}

}  // namespace

ButtonIcons::ButtonIcons(const Bytes& packages, const Bytes& pixels) {
    const auto part = [](const PackedFile& file, std::string_view name) {
        const auto found = std::ranges::find(file.parts, name, &PackedFile::Part::name);
        if (found == file.parts.end()) throw std::runtime_error("no " + std::string(name) + " in the boot archive");
        return found->data;
    };
    Bytes package = part(read_nested_file(part(read_packed_data(packages), "loading_game_m.pak")), "loading_game.spr");
    const Bytes textures = part(read_nested_file(part(read_packed_data(pixels), "loading_game_v.pak")), "loading_game.vram");
    for_textures(package, [&](std::string_view name, const uint8_t* head) {
        const size_t end = name.find("_PS3_icon");
        if (end == name.npos || head[32] != kDxt5 || !(big(head) & kNotTiled) || big16(head + 16) != kIcon || big16(head + 18) != kIcon) return;
        if (uint64_t(big(head + 4)) + kIconBytes <= textures.size()) icons_[std::string(name.substr(0, end))] = decode(&textures[big(head + 4)]);
    });
    if (icons_.size() != 8) throw std::runtime_error("the PlayStation button pictures are not on this disc");
}

int ButtonIcons::replace(std::span<uint8_t> package, std::span<uint8_t> pixels) const {
    int changed = 0;
    for_textures(package, [&](std::string_view name, uint8_t* head) {
        const std::string_view button = button_in(name);
        const uint32_t width = big16(head + 16), height = big16(head + 18);
        // Without compression, a picture of this size just fits into the place that a compressed one has.
        if (button.empty() || width != height || (width != 32 && width != kIcon) || big(head + 12) < kIconBytes) return;
        if (!(big(head) & kNotTiled) || (head[32] != kDxt5 && head[32] != kPlain) || uint64_t(big(head + 4)) + kIconBytes > pixels.size()) return;
        uint8_t* const picture = &pixels[big(head + 4)];
        std::memset(picture, 0, kIconBytes);
        if (button == "all") {
            const uint32_t size = width * 3 / 8, middle = (width - size) / 2, last = width - size;
            put(icons_.at("sankaku"), picture, 256, middle, 0, size);
            put(icons_.at("sikaku"), picture, 256, 0, middle, size);
            put(icons_.at("maru"), picture, 256, last, middle, size);
            put(icons_.at("batsu"), picture, 256, middle, last, size);
        } else {
            put(icons_.find(button)->second, picture, 256, 0, 0, width);
        }
        head[32] = kPlain;
        ++changed;
    });
    return changed;
}

}  // namespace rb2::modloader
