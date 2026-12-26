// Checks what two PCs send each other in online modes: ../Game/src/online_packets.h
#include "../Game/src/online_packets.h"

#include <cstdio>
#include <cstdlib>
#include <random>

using namespace online;

static void check(bool good, const char* what) {
    std::printf("%s %s\n", good ? "ok    " : "FAILED", what);
    if (!good) std::exit(1);
}

int main() {
    Match match;
    for (size_t i = 0; i < kInfo; i++) match.info[i] = uint8_t(i * 7);
    match.open = 1, match.filled = 3, match.mods = 0x12345678, match.contexts = {{0x800A, 1}, {5, 0xFFFFFFFF}}, match.word = {1, 2, 3};
    match.properties[0x20000006] = {2, 9, 8};
    Writer writer;
    write(writer, Head{kFound, 1001, 1000, 0x0A010203, 0x0A040506, {1, 2, 3}}), write(writer, match);

    Reader reader{writer.out.data(), writer.out.size()};
    const auto head = read_head(reader);
    check(head && head->kind == kFound && head->from_port == 1001 && head->to_port == 1000 && head->from == 0x0A010203 && head->to == 0x0A040506 && head->match[2] == 3, "head of a packet");
    const auto again = read_match(reader);
    check(again && again->info == match.info && again->open == 1 && again->filled == 3 && again->mods == match.mods && again->contexts == match.contexts && again->properties == match.properties && again->word == match.word, "a match");

    bool refused = true;
    for (size_t size = 0; size < writer.out.size(); size++) {  // in memory of its own, so that a tool like ASan sees a step too far
        const std::vector<uint8_t> part(writer.out.begin(), writer.out.begin() + long(size));
        Reader cut{part.data(), part.size()};
        refused &= !read_head(cut) || !read_match(cut);
    }
    check(refused, "packets that end too early are refused");
    std::mt19937 chance(1);
    for (int i = 0; i < 200000; i++) {
        std::vector<uint8_t> damaged(writer.out.begin(), writer.out.end());
        for (int j = 0; j < 4; j++) damaged[chance() % damaged.size()] = uint8_t(chance());
        Reader bad{damaged.data(), damaged.size()};
        if (read_head(bad)) (void)read_match(bad);
    }
    check(true, "200000 damaged packets");

    namespace fs = std::filesystem;
    const fs::path folder = fs::temp_directory_path() / ("rb2 online " + std::to_string(std::random_device{}()));
    const auto put = [&](const char* name, const char* text) { fs::create_directories((folder / name).parent_path()), std::ofstream(folder / name) << text; };
    const uint32_t none = mods_mark(folder);
    put("Characters/000_X/a.ini", "power=1");
    const uint32_t one = mods_mark(folder);
    put("Mods/Disabled/b.rb2mod", "off"), put("Music/c.adx", "song"), put("Cache/d", "x");
    const uint32_t same = mods_mark(folder);
    put("Characters/000_X/a.ini", "power=2");
    const uint32_t other = mods_mark(folder);
    fs::remove_all(folder);
    check(none != one && one == same && one != other, "the same mods or not");
}
