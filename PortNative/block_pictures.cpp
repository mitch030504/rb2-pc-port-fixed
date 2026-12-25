#include "block_pictures.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

namespace rb2::modloader {
namespace {

// ---- BC7, by its public description: eight ways to share 128 bits between colours and the pixels' places between them ----

struct Mode {
    uint8_t parts, part_bits, turn_bits, pick_bits, colour, alpha, own_bits, shared_bits, index, second_index;
};
constexpr std::array<Mode, 8> kModes{{{3, 4, 0, 0, 4, 0, 1, 0, 3, 0}, {2, 6, 0, 0, 6, 0, 0, 1, 3, 0}, {3, 6, 0, 0, 5, 0, 0, 0, 2, 0}, {2, 6, 0, 0, 7, 0, 1, 0, 2, 0},
                                      {1, 0, 2, 1, 5, 6, 0, 0, 2, 3}, {1, 0, 2, 0, 7, 8, 0, 0, 2, 2}, {1, 0, 0, 0, 7, 7, 1, 0, 4, 0}, {2, 6, 0, 0, 5, 5, 1, 0, 2, 0}}};
// Which of two parts a pixel belongs to: a bit for each, the first pixel lowest.
constexpr std::array<uint16_t, 64> kTwo{0xcccc, 0x8888, 0xeeee, 0xecc8, 0xc880, 0xfeec, 0xfec8, 0xec80, 0xc800, 0xffec, 0xfe80, 0xe800, 0xffe8, 0xff00, 0xfff0, 0xf000,
                                        0xf710, 0x008e, 0x7100, 0x08ce, 0x008c, 0x7310, 0x3100, 0x8cce, 0x088c, 0x3110, 0x6666, 0x366c, 0x17e8, 0x0ff0, 0x718e, 0x399c,
                                        0xaaaa, 0xf0f0, 0x5a5a, 0x33cc, 0x3c3c, 0x55aa, 0x9696, 0xa55a, 0x73ce, 0x13c8, 0x324c, 0x3bdc, 0x6996, 0xc33c, 0x9966, 0x0660,
                                        0x0272, 0x04e4, 0x4e40, 0x2720, 0xc936, 0x936c, 0x39c6, 0x639c, 0x9336, 0x9cc6, 0x817e, 0xe718, 0xccf0, 0x0fcc, 0x7744, 0xee22};
// The same for three: two bits each.
constexpr std::array<uint32_t, 64> kThree{0xaa685050, 0x6a5a5040, 0x5a5a4200, 0x5450a0a8, 0xa5a50000, 0xa0a05050, 0x5555a0a0, 0x5a5a5050, 0xaa550000, 0xaa555500, 0xaaaa5500, 0x90909090, 0x94949494,
                                          0xa4a4a4a4, 0xa9a59450, 0x2a0a4250, 0xa5945040, 0x0a425054, 0xa5a5a500, 0x55a0a0a0, 0xa8a85454, 0x6a6a4040, 0xa4a45000, 0x1a1a0500, 0x0050a4a4, 0xaaa59090,
                                          0x14696914, 0x69691400, 0xa08585a0, 0xaa821414, 0x50a4a450, 0x6a5a0200, 0xa9a58000, 0x5090a0a8, 0xa8a09050, 0x24242424, 0x00aa5500, 0x24924924, 0x24499224,
                                          0x50a50a50, 0x500aa550, 0xaaaa4444, 0x66660000, 0xa5a0a5a0, 0x50a050a0, 0x69286928, 0x44aaaa44, 0x66666600, 0xaa444444, 0x54a854a8, 0x95809580, 0x96969600,
                                          0xa85454a8, 0x80959580, 0xaa141414, 0x96960000, 0xaaaa1414, 0xa05050a0, 0xa0a5a5a0, 0x96000000, 0x40804080, 0xa9a8a9a8, 0xaaaaaa44, 0x2a4a5254};
// The first pixel of a part says one bit less. It is pixel 0 for the first part, and these for the others.
constexpr std::array<uint8_t, 64> kSecondOfTwo{15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 2, 8, 2, 2, 8, 8, 15, 2, 8, 2, 2, 8, 8, 2, 2,
                                               15, 15, 6, 8, 2, 8, 15, 15, 2, 8, 2, 2, 2, 15, 15, 6, 6, 2, 6, 8, 15, 15, 2, 2, 15, 15, 15, 15, 15, 2, 2, 15};
constexpr std::array<uint8_t, 64> kSecondOfThree{3, 3, 15, 15, 8, 3, 15, 15, 8, 8, 6, 6, 6, 5, 3, 3, 3, 3, 8, 15, 3, 3, 6, 10, 5, 8, 8, 6, 8, 5, 15, 15,
                                                 8, 15, 3, 5, 6, 10, 8, 15, 15, 3, 15, 5, 15, 15, 15, 15, 3, 15, 5, 5, 5, 8, 5, 10, 5, 10, 8, 13, 15, 12, 3, 3};
constexpr std::array<uint8_t, 64> kThirdOfThree{15, 8, 8, 3, 15, 15, 3, 8, 15, 15, 15, 15, 15, 15, 15, 8, 15, 8, 15, 3, 15, 8, 15, 8, 3, 15, 6, 10, 15, 15, 10, 8,
                                                15, 3, 15, 10, 10, 8, 9, 10, 6, 15, 8, 15, 3, 6, 6, 8, 15, 3, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 3, 15, 15, 8};
constexpr std::array<uint8_t, 4> kSteps2{0, 21, 43, 64};
constexpr std::array<uint8_t, 8> kSteps3{0, 9, 18, 27, 37, 46, 55, 64};
constexpr std::array<uint8_t, 16> kSteps4{0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64};

struct Bits {
    const uint8_t* from;
    uint32_t at = 0;
    uint32_t take(uint32_t count) {
        uint32_t value = 0;
        for (uint32_t i = 0; i < count; ++i, ++at) value |= uint32_t(from[at / 8] >> at % 8 & 1) << i;
        return value;
    }
};

using Block = std::array<std::array<uint8_t, 4>, 16>;

void unpack_block(const uint8_t* from, Block& out) {
    out = {};
    uint32_t number = 0;
    while (number < 8 && !(from[0] >> number & 1)) ++number;
    if (number == 8) return;
    const Mode& mode = kModes[number];
    Bits bits{from, number + 1};
    const uint32_t shape = bits.take(mode.part_bits), turn = bits.take(mode.turn_bits), pick = bits.take(mode.pick_bits), ends = mode.parts * 2u;
    std::array<std::array<uint32_t, 4>, 6> end{};
    for (uint32_t c = 0; c < 4; ++c)
        for (uint32_t e = 0; e < ends; ++e) end[e][c] = bits.take(c < 3 ? mode.colour : mode.alpha);
    std::array<uint32_t, 6> low{};
    for (uint32_t e = 0; e < ends; ++e)
        if (mode.own_bits) low[e] = bits.take(1);
        else if (mode.shared_bits) low[e] = e % 2 ? low[e - 1] : bits.take(1);
    const uint32_t extra = mode.own_bits || mode.shared_bits;
    for (uint32_t e = 0; e < ends; ++e)
        for (uint32_t c = 0; c < 4; ++c) {
            const uint32_t size = c < 3 ? mode.colour : mode.alpha;
            if (!size) {
                end[e][c] = 255;
                continue;
            }
            const uint32_t all = size + extra, value = (extra ? end[e][c] << 1 | low[e] : end[e][c]) << (8 - all);
            end[e][c] = value | value >> all;
        }
    const auto part_of = [&](uint32_t pixel) { return mode.parts == 1 ? 0 : mode.parts == 2 ? kTwo[shape] >> pixel & 1 : kThree[shape] >> pixel * 2 & 3; };
    const auto is_first = [&](uint32_t pixel) { return pixel == 0 || (mode.parts == 2 && pixel == kSecondOfTwo[shape]) || (mode.parts == 3 && (pixel == kSecondOfThree[shape] || pixel == kThirdOfThree[shape])); };
    std::array<std::array<uint32_t, 16>, 2> index{};
    for (uint32_t i = 0; i < 16; ++i) index[0][i] = bits.take(mode.index - is_first(i));
    for (uint32_t i = 0; mode.second_index && i < 16; ++i) index[1][i] = bits.take(mode.second_index - (i == 0));
    const auto step = [](uint32_t size, uint32_t i) { return uint32_t(size == 2 ? kSteps2[i] : size == 3 ? kSteps3[i] : kSteps4[i]); };
    for (uint32_t i = 0; i < 16; ++i) {
        const uint32_t part = part_of(i);
        const uint32_t first = step(mode.index, index[0][i]), second = mode.second_index ? step(mode.second_index, index[1][i]) : first;
        for (uint32_t c = 0; c < 4; ++c) {
            const uint32_t at = (c < 3) != bool(pick) ? first : second;
            out[i][c] = uint8_t(((64 - at) * end[part * 2][c] + at * end[part * 2 + 1][c] + 32) >> 6);
        }
        if (turn) std::swap(out[i][3], out[i][turn - 1]);
    }
}

// ---- DXT ----

using Colour = std::array<float, 3>;
uint16_t packed(const Colour& c) {
    const auto part = [&](size_t i, float most) { return uint32_t(std::lround(std::clamp(c[i], 0.f, 255.f) * most / 255)); };
    return uint16_t(part(0, 31) << 11 | part(1, 63) << 5 | part(2, 31));
}
Colour unpacked(uint16_t c) { return {float(c >> 11) * 255 / 31, float(c >> 5 & 63) * 255 / 63, float(c & 31) * 255 / 31}; }

template <bool kAlwaysFour>
void unpack_colours(const uint8_t* from, Block& out) {
    const auto first = uint16_t(from[0] | from[1] << 8), second = uint16_t(from[2] | from[3] << 8);
    std::array<Colour, 4> four{unpacked(first), unpacked(second)};
    const bool hole = !kAlwaysFour && first <= second;
    for (size_t c = 0; c < 3; ++c) four[2][c] = hole ? (four[0][c] + four[1][c]) / 2 : (2 * four[0][c] + four[1][c]) / 3, four[3][c] = hole ? 0 : (four[0][c] + 2 * four[1][c]) / 3;
    for (size_t i = 0; i < 16; ++i) {
        const uint32_t which = from[4 + i / 4] >> i % 4 * 2 & 3;
        for (size_t c = 0; c < 3; ++c) out[i][c] = uint8_t(std::lround(four[which][c]));
        out[i][3] = hole && which == 3 ? 0 : 255;
    }
}

void unpack_dxt5(const uint8_t* from, Block& out) {
    unpack_colours<true>(from + 8, out);
    uint64_t choice = 0;
    for (size_t i = 0; i < 6; ++i) choice |= uint64_t(from[2 + i]) << i * 8;
    const int first = from[0], second = from[1], steps = first > second ? 7 : 5;
    for (size_t i = 0; i < 16; ++i) {
        const int which = int(choice >> i * 3 & 7);
        out[i][3] = uint8_t(which == 0 ? first : which == 1 ? second : which > steps ? (which == 6 ? 0 : 255) : ((steps + 1 - which) * first + (which - 1) * second) / steps);
    }
}

void pack_colours(const std::array<const uint8_t*, 16>& pixels, uint8_t* to) {
    Colour middle{};
    for (const uint8_t* p : pixels)
        for (size_t c = 0; c < 3; ++c) middle[c] += p[c] / 16.f;
    std::array<Colour, 3> spread{};
    for (const uint8_t* p : pixels)
        for (size_t a = 0; a < 3; ++a)
            for (size_t b = 0; b < 3; ++b) spread[a][b] += (p[a] - middle[a]) * (p[b] - middle[b]);
    // The line along which the colours differ most.
    Colour line{spread[0][0] + 1, spread[1][1] + 1, spread[2][2] + 1};
    for (int turn = 0; turn < 6; ++turn) {
        Colour next{};
        for (size_t a = 0; a < 3; ++a)
            for (size_t b = 0; b < 3; ++b) next[a] += spread[a][b] * line[b];
        const float length = std::hypot(next[0], next[1], next[2]);
        if (!(length > 1e-3f)) break;
        for (size_t c = 0; c < 3; ++c) line[c] = next[c] / length;
    }
    const float length = std::hypot(line[0], line[1], line[2]);
    float low = 0, high = 0;
    for (const uint8_t* p : pixels) {
        float along = 0;
        for (size_t c = 0; c < 3; ++c) along += (p[c] - middle[c]) * line[c] / length;
        low = std::min(low, along), high = std::max(high, along);
    }
    const auto at = [&](float along) { return packed({middle[0] + line[0] / length * along, middle[1] + line[1] / length * along, middle[2] + line[2] / length * along}); };
    uint16_t first = at(high), second = at(low);
    if (first < second) std::swap(first, second);  // so that all four are colours
    std::array<Colour, 4> four{unpacked(first), unpacked(second)};
    for (size_t c = 0; c < 3; ++c) four[2][c] = (2 * four[0][c] + four[1][c]) / 3, four[3][c] = (four[0][c] + 2 * four[1][c]) / 3;
    uint32_t choice = 0;
    for (size_t i = 0; i < 16 && first != second; ++i) {
        uint32_t best = 0;
        float least = 1e9f;
        for (uint32_t n = 0; n < 4; ++n) {
            float off = 0;
            for (size_t c = 0; c < 3; ++c) off += (pixels[i][c] - four[n][c]) * (pixels[i][c] - four[n][c]);
            if (off < least) least = off, best = n;
        }
        choice |= best << i * 2;
    }
    for (size_t i = 0; i < 2; ++i) to[i] = uint8_t(first >> i * 8), to[2 + i] = uint8_t(second >> i * 8);
    for (size_t i = 0; i < 4; ++i) to[4 + i] = uint8_t(choice >> i * 8);
}

void pack_alpha(const std::array<const uint8_t*, 16>& pixels, uint8_t* to) {
    int low = 255, high = 0;
    for (const uint8_t* p : pixels) low = std::min<int>(low, p[3]), high = std::max<int>(high, p[3]);
    to[0] = uint8_t(high), to[1] = uint8_t(low);
    uint64_t choice = 0;
    for (size_t i = 0; i < 16 && high > low; ++i) {
        const int step = ((high - pixels[i][3]) * 7 + (high - low) / 2) / (high - low);  // 0: high, 7: low
        choice |= uint64_t(step == 0 ? 0 : step == 7 ? 1 : step + 1) << i * 3;
    }
    for (size_t i = 0; i < 6; ++i) to[2 + i] = uint8_t(choice >> i * 8);
}

}  // namespace

namespace {

Bytes unpack(std::span<const uint8_t> data, uint32_t width, uint32_t height, size_t size, void (*unpack_one)(const uint8_t*, Block&)) {
    const size_t across = (width + 3) / 4, down = (height + 3) / 4;
    if (data.size() < across * down * size) throw std::runtime_error("a picture ends too early");
    Bytes out(size_t(width) * height * 4);
    Block block;
    for (size_t y = 0; y < down; ++y)
        for (size_t x = 0; x < across; ++x) {
            unpack_one(&data[(y * across + x) * size], block);
            for (size_t i = 0; i < 16; ++i)
                if (const size_t px = x * 4 + i % 4, py = y * 4 + i / 4; px < width && py < height) std::ranges::copy(block[i], &out[(py * width + px) * 4]);
        }
    return out;
}

}  // namespace

Bytes unpack_bc7(std::span<const uint8_t> data, uint32_t width, uint32_t height) { return unpack(data, width, height, 16, unpack_block); }
Bytes unpack_dxt(std::span<const uint8_t> data, uint32_t width, uint32_t height, bool alpha) { return unpack(data, width, height, alpha ? 16 : 8, alpha ? unpack_dxt5 : unpack_colours<false>); }

Bytes pack_dxt(std::span<const uint8_t> pixels, uint32_t width, uint32_t height, bool alpha) {
    const size_t across = (width + 3) / 4, down = (height + 3) / 4, size = alpha ? 16 : 8;
    if (pixels.size() < size_t(width) * height * 4) throw std::runtime_error("a picture ends too early");
    Bytes out(across * down * size);
    std::array<const uint8_t*, 16> block;
    for (size_t y = 0; y < down; ++y)
        for (size_t x = 0; x < across; ++x) {
            for (size_t i = 0; i < 16; ++i) block[i] = &pixels[(std::min<size_t>(y * 4 + i / 4, height - 1) * width + std::min<size_t>(x * 4 + i % 4, width - 1)) * 4];
            uint8_t* to = &out[(y * across + x) * size];
            if (alpha) pack_alpha(block, to), to += 8;
            pack_colours(block, to);
        }
    return out;
}

}  // namespace rb2::modloader
