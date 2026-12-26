// Test of Game/src/tag_team_replay.h: the partners of a saved replay.
#include "../Game/src/tag_team_replay.h"

#include <cstdio>
#include <cstdlib>
#include <sstream>

static void check(bool good, const char* what) {
    if (!good) std::printf("WRONG: %s\n", what), std::exit(1);
}

int main() {
    using namespace tag_team;
    Kept kept{.seed = 0xFFFFFFFF, .mode = 3, .pressed = {{}, {}, {0, 0, 0, 5, 5, ~0ull}, {7}, std::vector<uint64_t>(kMostPictures, 9), {}}};
    kept.chosen[0] = {{0, 1}, {40, 5}}, kept.chosen[1] = {{17999, 4}}, kept.names = {{0, "Goku"}, {99, "Android #17 \"x\""}, {107, ""}};
    std::ostringstream out;
    write(out, kept, ~1ull);
    const std::string text = out.str();
    const auto from = [](const std::string& t, uint32_t seed = 0xFFFFFFFF, uint64_t pads = ~1ull) {
        std::istringstream in(t);
        return read(in, seed, pads, 50);
    };
    const auto back = from(text);
    check(back && back->seed == kept.seed && back->mode == 3 && back->pressed == kept.pressed && back->chosen[0] == kept.chosen[0] && back->chosen[1] == kept.chosen[1] && back->names == kept.names, "the same comes back");
    check(text.size() < 250, "equal pictures take no room");
    check(!from(text, 1) && !from(text, 0xFFFFFFFF, 1), "another fight");
    for (size_t size = 0; size + 2 < text.size(); ++size) check(!from(text.substr(0, size)), "a file that ends early");
    const std::string head = "RB2TagTeam 1 5 1 ";
    check(!from(head + "3 7\n", 1, 5) && !from(head + "51 1\n", 1, 5) && !from(head + "1 1\n", 1, 5), "more fighters than there are");
    check(!from(head + "2 1\n18001 0 0\n0\n0\n", 1, 5) && !from(head + "2 1\n18446744073709551615 0 0\n0\n0\n", 1, 5) && !from(head + "2 1\n-1 0 0\n0\n0\n", 1, 5), "more pictures than there are");
    check(!from(head + "2 0\n1 0 4\n0\n", 1, 5) && !from(head + "2 0\n1 0 -1\n0\n", 1, 5) && !from(head + "2 0\n1 0 2\n0\n", 1, 5) && from(head + "2 0\n1 0 3\n0\n0\n", 1, 5), "an opponent that is none");
    std::puts("good");
}
