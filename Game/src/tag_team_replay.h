#pragma once
// What the game does not keep of a Tag Team fight for its replay, and the text file of it that goes with a saved replay.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <istream>
#include <map>
#include <optional>
#include <ostream>
#include <string>
#include <vector>

namespace tag_team {

constexpr uint32_t kMostPictures = 18000;  // of a fight that the game keeps

struct Kept {
    uint32_t seed = 0;                           // the fight's number
    int mode = 0;                                // as TagTeam()
    std::vector<std::vector<uint64_t>> pressed;  // by fighter and picture: what each partner presses
    std::map<uint32_t, int> chosen[2];           // by picture: whom the players choose
    std::map<uint32_t, std::string> names;       // of the characters, only in the file: the game shows a replay without having them at hand
};

// Pads: a number made of what both sides press, which tells fights with the same number apart.
inline void write(std::ostream& out, const Kept& kept, uint64_t pads) {
    out << "RB2TagTeam 1 " << pads << ' ' << kept.seed << ' ' << kept.mode << ' ' << kept.pressed.size() << '\n';
    for (const auto& list : kept.pressed) {
        for (auto at = list.begin(); at != list.end();) {
            const auto end = std::find_if(at, list.end(), [&](uint64_t now) { return now != *at; });
            out << end - at << ' ' << *at << ' ', at = end;
        }
        out << "0\n";
    }
    for (const auto& chosen : kept.chosen) {
        out << chosen.size();
        for (const auto& [picture, who] : chosen) out << ' ' << picture << ' ' << who;
        out << '\n';
    }
    out << kept.names.size() << '\n';
    for (const auto& [character, its] : kept.names) out << character << ' ' << std::quoted(its) << '\n';
}

// Nothing if it belongs to another fight or is damaged.
inline std::optional<Kept> read(std::istream& in, uint32_t seed, uint64_t pads, int most) {
    std::string name;
    int version = 0;
    uint64_t its_pads = 0;
    size_t fighters = 0;
    Kept kept;
    if (!(in >> name >> version >> its_pads >> kept.seed >> kept.mode >> fighters) || name != "RB2TagTeam" || version != 1) return {};
    if (its_pads != pads || kept.seed != seed || kept.mode < 2 || kept.mode > most || fighters > size_t(kept.mode) * 2) return {};
    kept.pressed.resize(fighters);
    for (auto& list : kept.pressed)
        for (uint64_t times = 0, what = 0;;) {
            if (!(in >> times)) return {};
            if (!times) break;
            if (times > kMostPictures - list.size() || !(in >> what)) return {};
            list.insert(list.end(), times, what);
        }
    for (int side = 0; side < 2; ++side) {
        size_t choices = 0;
        if (!(in >> choices)) return {};
        for (uint32_t picture = 0; choices; --choices) {
            int who = 0;
            if (!(in >> picture >> who) || who < 0 || who >= kept.mode * 2 || (who & 1) == side) return {};
            kept.chosen[side][picture] = who;
        }
    }
    size_t names = 0;
    if (!(in >> names)) return {};
    for (uint32_t character = 0; names; --names)
        if (!(in >> character >> std::quoted(name))) return {};
        else kept.names[character] = name;
    return kept;
}

}  // namespace tag_team
