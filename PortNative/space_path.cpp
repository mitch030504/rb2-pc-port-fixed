#include "space_path.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <string_view>

namespace rb2::modloader {
namespace {

using Point = SpacePath::Point;
using Turn = std::array<float, 4>;

struct Reader {
    std::span<const uint8_t> file;
    uint32_t number(uint64_t at) const {
        if (at + 4 > file.size()) throw std::runtime_error("ends too early");
        return uint32_t(file[at]) << 24 | file[at + 1] << 16 | file[at + 2] << 8 | file[at + 3];
    }
    float decimal(uint64_t at) const {
        const float value = std::bit_cast<float>(number(at));
        if (!std::isfinite(value)) throw std::runtime_error("has a number that is none");
        return value;
    }
    std::string_view text(uint32_t at) const {
        if (at >= file.size()) throw std::runtime_error("ends too early");
        const auto* const from = reinterpret_cast<const char*>(&file[at]);
        return {from, strnlen(from, file.size() - at)};
    }
};

// Three numbers of 20 bits; the top 4 bits say which one of the four is missing. Together they have the length 1.
Turn read_turn(const Reader& in, uint64_t at) {
    const uint64_t packed = uint64_t(in.number(at)) << 32 | in.number(at + 4);
    const size_t missing = packed >> 60;
    if (missing > 3) throw std::runtime_error("has a turn of an unknown kind");
    Turn turn{};
    float rest = 1;
    for (size_t i = 0, part = 0; i < 4; ++i)
        if (i != missing) turn[i] = (float(packed >> 20 * part++ & 0xFFFFF) / 1048575 - .5f) * 1.4142135f, rest -= turn[i] * turn[i];
    turn[missing] = std::sqrt(std::max(rest, 0.f));
    return turn;
}

Point turned(const Turn& turn, const Point& p) {
    const auto [x, y, z, w] = turn;
    const Point t{2 * (y * p[2] - z * p[1]), 2 * (z * p[0] - x * p[2]), 2 * (x * p[1] - y * p[0])};
    return {p[0] + w * t[0] + y * t[2] - z * t[1], p[1] + w * t[1] + z * t[0] - x * t[2], p[2] + w * t[2] + x * t[1] - y * t[0]};
}

}  // namespace

SpacePath::SpacePath(std::span<const uint8_t> file) {
    constexpr uint32_t kMostBones = 512, kMostKeys = 65536;
    const Reader in{file};
    if (in.number(8) != 5) throw std::runtime_error("is not an animation of the game");
    const uint32_t bones = in.number(16), extras = in.number(32);
    if (bones > kMostBones || extras > kMostBones) throw std::runtime_error("has too many bones");
    const auto read = [&](auto& keys, uint32_t count, uint64_t ticks, auto&& value) {
        if (count > kMostKeys) throw std::runtime_error("has too many keys");
        for (uint32_t i = 0; i < count; ++i) {
            keys.push_back({in.decimal(ticks + i * 4), value(i)});
            if (i && keys[i].tick < keys[i - 1].tick) throw std::runtime_error("has keys that go back in time");
        }
    };
    for (uint32_t i = 0; i < bones; ++i) {
        const uint64_t bone = in.number(20) + uint64_t(i) * 48;
        const std::string_view name = in.text(in.number(bone));
        const size_t which = name == "|camera1" ? 0 : 1;
        if ((which && name != "UTILITY") || !places_[which].empty()) continue;
        const uint64_t place = in.number(bone + 32), turn = in.number(bone + 36);
        read(places_[which], in.number(bone + 8), in.number(bone + 20), [&](uint32_t k) { return Point{in.decimal(place + k * 16), in.decimal(place + k * 16 + 4), in.decimal(place + k * 16 + 8)}; });
        read(turns_[which], in.number(bone + 12), in.number(bone + 24), [&](uint32_t k) { return read_turn(in, turn + k * 8); });
    }
    for (uint32_t i = 0; i < extras; ++i) {
        const uint64_t extra = in.number(36) + uint64_t(i) * 16;
        if (in.text(in.number(extra)) != "|camera1" || !angles_.empty()) continue;
        const uint64_t values = in.number(extra + 12);
        read(angles_, in.number(extra + 4), in.number(extra + 8), [&](uint32_t k) { return std::array{std::clamp(in.decimal(values + k * 4), .02f, 2.8f)}; });
    }
    for (size_t which = 0; which < 2; ++which)
        if (places_[which].empty() || turns_[which].empty()) throw std::runtime_error("has no camera, or no place for the attack");
    if (angles_.empty()) angles_.push_back({0, {.4f}});  // as in the original
}

template <size_t kNumbers>
std::array<float, kNumbers> SpacePath::between(const std::vector<Key<kNumbers>>& keys, float tick) {
    const auto after = std::ranges::upper_bound(keys, tick, {}, &Key<kNumbers>::tick);
    if (after == keys.begin()) return keys.front().value;
    if (after == keys.end()) return keys.back().value;
    const auto& from = *(after - 1);
    const float part = (tick - from.tick) / (after->tick - from.tick);
    float same = 1;
    if constexpr (kNumbers == 4) {  // of the two ways round, the short one
        float together = 0;
        for (size_t i = 0; i < 4; ++i) together += from.value[i] * after->value[i];
        same = together < 0 ? -1 : 1;
    }
    std::array<float, kNumbers> value;
    float size = 0;
    for (size_t i = 0; i < kNumbers; ++i) value[i] = std::lerp(from.value[i], after->value[i] * same, part), size += value[i] * value[i];
    if constexpr (kNumbers == 4)
        for (float& one : value) one /= std::max(std::sqrt(size), 1e-6f);
    return value;
}

SpacePath::Pose SpacePath::at(float tick) const {
    const Turn turn = between(turns_[0], tick);
    return {between(places_[0], tick), turned(turn, {0, 0, 1}), turned(turn, {0, 1, 0}), between(angles_, tick)[0]};
}

SpacePath::Point SpacePath::direction(float tick) const { return turned(between(turns_[1], tick), {0, 0, 1}); }

}  // namespace rb2::modloader
