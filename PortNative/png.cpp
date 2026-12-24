#include "png.h"

#include <algorithm>
#include <bit>
#include <cstdlib>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>

#include "mod_file.h"
#include "zip.h"

namespace rb2::modloader {
namespace {

constexpr uint32_t kMostPixels = 4096;

uint32_t number(std::string_view at) { return uint32_t(uint8_t(at[0])) << 24 | uint32_t(uint8_t(at[1])) << 16 | uint32_t(uint8_t(at[2])) << 8 | uint8_t(at[3]); }

// Each byte is stored as the difference to a guess from the bytes at the left, above, and at the left above.
uint8_t guess(int filter, int left, int above, int corner) {
    if (filter == 1) return uint8_t(left);
    if (filter == 2) return uint8_t(above);
    if (filter == 3) return uint8_t((left + above) / 2);
    if (filter != 4) return 0;
    const int sum = left + above - corner, a = std::abs(sum - left), b = std::abs(sum - above), c = std::abs(sum - corner);
    return uint8_t(a <= b && a <= c ? left : b <= c ? above : corner);
}

}  // namespace

std::pair<uint32_t, uint32_t> png_size(const std::filesystem::path& path) {
    std::istringstream in = open_mod_file(path);
    char head[24]{};
    if (!in.read(head, sizeof head) || !std::string_view(head, sizeof head).starts_with("\x89PNG\r\n\x1a\n")) throw std::runtime_error("not a PNG picture that the game can read");
    return {number(std::string_view(head + 16, 4)), number(std::string_view(head + 20, 4))};
}

Bytes read_png(const std::filesystem::path& path, uint32_t width, uint32_t height) {
    std::istringstream in = open_mod_file(path);
    const std::string file{std::istreambuf_iterator<char>(in), {}};
    const auto fail = [] { throw std::runtime_error("not a PNG picture that the game can read"); };
    if (!file.starts_with("\x89PNG\r\n\x1a\n")) fail();
    std::string_view head, colors, clear;
    std::string packed;
    for (std::string_view rest = std::string_view(file).substr(8); rest.size() >= 12;) {
        const uint32_t length = number(rest);
        if (length > rest.size() - 12) fail();
        const std::string_view kind = rest.substr(4, 4), data = rest.substr(8, length);
        if (kind == "IHDR") head = data;
        if (kind == "PLTE") colors = data;
        if (kind == "tRNS") clear = data;
        if (kind == "IDAT") packed += data;
        rest.remove_prefix(length + 12);
    }
    if (head.size() != 13 || packed.size() < 6 || head[8] < 1 || head[8] > 16 || !std::has_single_bit(uint8_t(head[8])) || head[12]) fail();
    const uint32_t wide = number(head), high = number(head.substr(4)), kind = uint8_t(head[9]);
    const uint32_t channels = kind == 0 || kind == 3 ? 1 : kind == 4 ? 2 : kind == 2 ? 3 : kind == 6 ? 4 : 0, bits = uint8_t(head[8]), size = std::max(bits / 8, 1u), step = channels * size;  // of 16 bits the first 8 are enough
    const uint32_t row = bits < 8 ? (uint64_t(wide) * bits + 7) / 8 : wide * step;
    if (!channels || (kind == 3 && size != 1) || (bits < 8 && channels != 1) || !wide || !high || wide > kMostPixels || high > kMostPixels) fail();
    std::string pixels = zip::inflate(std::string_view(packed).substr(2, packed.size() - 6), uint64_t(row + 1) * high);
    const auto at = [&](uint32_t x, uint32_t y) -> char& { return pixels[size_t(y) * (row + 1) + 1 + x]; };
    for (uint32_t y = 0; y < high; ++y) {
        const int filter = pixels[size_t(y) * (row + 1)];
        for (uint32_t x = 0; filter && x < row; ++x) {
            const bool left = x >= step;
            at(x, y) = char(at(x, y) + guess(filter, left ? uint8_t(at(x - step, y)) : 0, y ? uint8_t(at(x, y - 1)) : 0, left && y ? uint8_t(at(x - step, y - 1)) : 0));
        }
    }
    // One number of a pixel, 0 to 255, or the number of its colour.
    const auto value = [&](uint32_t x, uint32_t y) -> uint32_t {
        if (bits >= 8) return uint8_t(at(x * step, y));
        const uint32_t most = (1u << bits) - 1, number = uint8_t(at(x * bits / 8, y)) >> (8 - bits - x * bits % 8) & most;
        return kind == 3 ? number : number * 255 / most;
    };
    Bytes picture(size_t(width) * height * 4);
    for (uint32_t i = 0; i < width * height; ++i) {
        const uint32_t left = i % width * wide / width, top = i / width * high / height;
        const uint32_t right = std::max(left + 1, (i % width + 1) * wide / width), bottom = std::max(top + 1, (i / width + 1) * high / height);
        uint32_t sum[4]{};
        for (uint32_t y = top; y < bottom; ++y)
            for (uint32_t x = left; x < right; ++x) {
                const uint32_t first = value(x, y);
                uint32_t alpha = 255, color[3]{first, first, first};
                if (kind == 3) {
                    if (first * 3 + 2 >= colors.size()) fail();
                    for (uint32_t c = 0; c < 3; ++c) color[c] = uint8_t(colors[first * 3 + c]);
                    if (first < clear.size()) alpha = uint8_t(clear[first]);
                } else {
                    if (channels >= 3) color[1] = uint8_t(at(x * step + size, y)), color[2] = uint8_t(at(x * step + 2 * size, y));
                    if (channels % 2 == 0) alpha = uint8_t(at(x * step + step - size, y));
                }
                sum[0] += alpha;
                for (uint32_t c = 0; c < 3; ++c) sum[c + 1] += color[c] * alpha;
            }
        if (!sum[0]) continue;
        picture[i * 4] = uint8_t(sum[0] / ((right - left) * (bottom - top)));
        for (uint32_t c = 1; c < 4; ++c) picture[i * 4 + c] = uint8_t(sum[c] / sum[0]);
    }
    return picture;
}

}  // namespace rb2::modloader
