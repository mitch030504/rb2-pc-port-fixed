// Prints what the real RB2Effects.dll makes of each pack, in the same form as Xv2Pack, so the two can be diffed.
// Build: x86_64-w64-mingw32-g++ -std=c++20 -static compare_with_dll.cpp -o compare_with_dll.exe
// Run:   wine compare_with_dll.exe RB2Effects.dll FILE...
// Packs go through the public functions. Loose .eepk, .emb, .emm, .ema, .emo, .bsa, .emp, .etr and .json files go straight to the DLL's own parsers, at
// addresses that only fit the RB2Effects.dll of port version 1.0. A parser that rejects a loose file ends the program.
#include "rb2effects.h"
#ifdef _WIN32
#include <windows.h>
#else  // for the rebuilt library, see check_library.sh
#include <dlfcn.h>
#define HMODULE void*
#define LoadLibraryA(name) dlopen(name, RTLD_NOW)
#define GetProcAddress dlsym
#endif
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include <fstream>
#include <iterator>

// .NET objects: strings hold their length at 8 and UTF-16 text at 12, arrays their length at 8 and items at 16,
// lists their array at 8 and count at 16, dictionaries their 24-byte entries at 16 and count at 56.
using Obj = const uint8_t*;
template <class T> T at(Obj o, size_t i) { T t; memcpy(&t, o + i, sizeof t); return t; }
static int len(Obj list) { return at<int>(list, 16); }
static Obj item(Obj list, int i) { return at<Obj>(at<Obj>(list, 8), 16 + 8 * i); }
static std::string text(Obj s) {
    if (!s) return "null";
    std::string r = "'"; char b[8];
    for (int i = 0; i < at<int>(s, 8); i++) { unsigned ch = at<uint16_t>(s, 12 + 2 * i); snprintf(b, sizeof b, ch >= ' ' && ch <= '~' ? "%c" : "\\u%04x", ch); r += b; }
    return r + "'";
}
static uint32_t fnv(Obj p, int n) { uint32_t h = 2166136261u; while (n-- > 0) h = (h ^ *p++) * 16777619u; return h; }

static void floats(Obj p, int n) { while (n-- > 0) { printf(" %08x", at<uint32_t>(p, 0)); p += 4; } }
static void skeleton(Obj s) {
    Obj bones = at<Obj>(s, 8), chains = at<Obj>(s, 16);
    for (int i = 0; i < len(bones); i++) {
        Obj b = item(bones, i); printf("  bone %s ", text(at<Obj>(b, 8)).c_str());
        for (int k = 0; k < 6; k++) printf(k ? ",%d" : "%d", at<uint16_t>(b, 0x1e + 2 * k));
        floats(b + 0x34, 16); if (b[0x74]) floats(b + 0x78, 16); printf("\n");
    }
    for (int i = 0; chains && i < len(chains); i++) {
        Obj c = item(chains, i), links = at<Obj>(c, 8); printf("  chain %d", c[16]);
        for (int k = 0; k < at<int>(links, 8); k++) printf(" %s=%08x", text(at<Obj>(links, 16 + 16 * k)).c_str(), at<uint32_t>(links, 24 + 16 * k));
        printf("\n");
    }
}

static void shorts(Obj a) { for (int i = 0; i < at<int>(a, 8); i++) printf(i ? ",%d" : " %d", at<uint16_t>(a, 16 + 2 * i)); }
static void mesh(Obj m) {
    Obj vertices = at<Obj>(m, 16), groups = at<Obj>(m, 24);
    printf("  mesh %x\n", at<int>(m, 0x30));
    for (int i = 0; i < at<int>(vertices, 8); i++) {
        Obj v = vertices + 16 + 76 * i;
        printf("  vertex %08x %08x", at<uint32_t>(v, 0x34), at<uint32_t>(v, 0x38));
        floats(v, 13); floats(v + 0x3c, 4); printf("\n");
    }
    for (int i = 0; i < len(groups); i++) {
        Obj g = item(groups, i), textures = at<Obj>(g, 16), pieces = at<Obj>(g, 24);
        printf("  group %s %d", text(at<Obj>(g, 8)).c_str(), at<int>(g, 0x20));
        for (int k = 0; k < at<int>(textures, 8); k++) { Obj t = textures + 16 + 16 * k; printf(" %d,%d,%d,%d,%d,%d,%08x,%08x", t[0], t[1], t[2], t[3], t[4], t[5], at<uint32_t>(t, 8), at<uint32_t>(t, 12)); }
        printf("\n");
        for (int k = 0; k < len(pieces); k++) {
            Obj p = item(pieces, k); printf("  piece %s %d", text(at<Obj>(p, 8)).c_str(), at<uint16_t>(p, 0x28));
            floats(p + 0x2c, 4); shorts(at<Obj>(p, 16)); shorts(at<Obj>(p, 24)); printf("\n");
        }
    }
}

static void hex(Obj p, int n) { while (n-- > 0) printf("%02x", *p++); }
// The DLL stores item fields grouped by size, so each type lists where its bytes come from: {object offset, length}, in file order.
struct Run { int at, n; };
struct Kind { int type, list; std::vector<Run> runs; };
static const Kind kinds[] = {
    {0, 0x28, {{0x14, 8}, {0xc, 8}}}, {1, 0x30, {{0xc, 48}}}, {2, 0x38, {{0xc, 8}}},
    {3, 0x40, {{0x34, 6}, {-0x4a, 1}, {-0x4c, 1}, {0xc, 40}, {0x3a, 16}}}, // a negative offset is a byte split into two nibbles
    {4, 0x48, {{0xc, 48}, {0x3c, 8}}}, {6, 0x50, {{0x18, 12}, {0xc, 12}}}, {7, 0x58, {{0xc, 8}}}, {8, 0x60, {{0x20, 4}, {0xc, 20}}},
    {10, 0x68, {{0xc, 8}}}, {12, 0x70, {{0xc, 20}}}, {13, 0x78, {{0x28, 4}, {0xc, 28}}}, {14, 0x80, {{0x60, 4}, {0xc, 84}}},
};
static void timeline(Obj entries) {
    for (int i = 0; i < len(entries); i++) {
        Obj e = item(entries, i), impacts = at<Obj>(e, 0x10), expiry = at<Obj>(e, 0x18);
        printf("  entry %d next %d ", at<int>(e, 0x88), at<int16_t>(e, 0xa0));
        hex(e + 0x8c, 4); hex(e + 0x94, 4); printf("%02x", e[0xa6] | e[0xa7] << 4); hex(e + 0xa8, 1); hex(e + 0x90, 4); hex(e + 0x98, 12); hex(e + 0xa4, 2); hex(at<Obj>(e, 8) + 16, 12);
        printf("\n");
        for (int k = 0; k < len(impacts); k++) { Obj p = item(impacts, k); printf("  impact %d %d %d ", at<uint16_t>(p, 0x18), at<uint16_t>(p, 0x1a), at<uint16_t>(p, 0x1c)); hex(p + 0x18, 8); hex(p + 8, 16); printf("\n"); }
        for (int k = 0; k < len(expiry); k++) { printf("  expiry "); hex(item(expiry, k) + 8, 8); printf("\n"); }
        for (auto& kind : kinds) {
            Obj list = at<Obj>(e, kind.list);
            for (int k = 0; list && k < len(list); k++) {
                Obj p = item(list, k); printf("  item %d %d %d ", kind.type, at<uint16_t>(p, 8), at<uint16_t>(p, 10));
                for (auto& r : kind.runs) if (r.at < 0) printf("%02x", p[-r.at] | p[1 - r.at] << 4); else hex(p + r.at, r.n);
                printf("\n");
            }
        }
    }
}

static void value(Obj v) {
    Obj base = at<Obj>(v, 8), frames = at<Obj>(v, 16);
    printf("%d%d%d", v[0x20], v[0x21], v[0x22]); floats(base + 16, at<int>(base, 8));
    for (int i = 0; i < len(frames); i++) { Obj f = item(frames, i), values = at<Obj>(f, 8); printf(" | %08x", at<uint32_t>(f, 16)); floats(values + 16, at<int>(values, 8)); }
    printf("\n");
}
static void curves(Obj list) {
    for (int i = 0; i < len(list); i++) {
        Obj c = item(list, i), keys = at<Obj>(c, 8);
        printf("  curve %d %d %d %d %d %08x %d", c[0x16], c[0x17], c[0x18] != 0, c[0x19], c[0x1a], at<uint32_t>(c, 16), at<uint16_t>(c, 20));
        for (int k = 0; k < len(keys); k++) { Obj key = at<Obj>(keys, 8) + 16 + 8 * k; printf(" %d:%08x", at<uint16_t>(key, 0), at<uint32_t>(key, 4)); }
        printf("\n");
    }
}
// Each step is an object offset and a length. A length of 0 prints the fixed part of the animated value stored there.
static void raw(Obj o, std::vector<Run> runs) {
    for (auto& r : runs) if (r.n) hex(o + r.at, r.n); else { Obj b = at<Obj>(at<Obj>(o, r.at), 8); hex(b + 16, 4 * at<int>(b, 8)); }
}
static void nodes(Obj list) {
    for (int i = 0; i < len(list); i++) {
        Obj n = item(list, i), emitter = at<Obj>(n, 0x20), emission = at<Obj>(n, 0x28), modifiers = at<Obj>(n, 0x38);
        int type = n[0x80], sub = n[0x81];
        printf("  node %s %d %d ", text(at<Obj>(n, 8)).c_str(), type, sub);
        raw(n, {{0x60, 2}, {0x83, 1}, {0x82, 1}, {0x81, 1}, {0x80, 1}, {0x62, 6}, {0x84, 4}, {0x68, 16}, {0x10, 0}, {0x4c, 4}, {0x88, 12}, {0x50, 4}, {0x18, 0}, {0x54, 4}, {0x94, 12}, {0x58, 4}, {0x78, 4}, {0x5c, 4}, {0x7c, 2}});
        printf(" "); hex(n + 0x7e, 2); printf(" ");
        std::vector<std::pair<int, Obj>> values = {{0x40, at<Obj>(n, 0x10)}, {0x60, at<Obj>(n, 0x18)}};
        auto add = [&](int offset, Obj o, int field) { values.push_back({offset, at<Obj>(o, field)}); };
        if (type == 1 && sub == 0) { raw(emitter, {{8, 0}, {0x38, 4}, {0x10, 0}, {0x3c, 4}, {0x28, 0}, {0x48, 4}, {0x50, 8}}); add(0xa0, emitter, 8); add(0xa8, emitter, 0x10); add(0xb0, emitter, 0x28); }
        if (type == 1 && sub == 1) { raw(emitter, {{0x18, 0}, {0x40, 4}, {0x10, 0}, {0x3c, 4}}); add(0xa0, emitter, 0x18); add(0xa8, emitter, 0x10); }
        if (type == 1 && sub > 1) { raw(emitter, {{8, 0}, {0x38, 4}, {0x10, 0}, {0x3c, 4}, {0x28, 0}, {0x48, 4}, {0x18, 0}, {0x40, 4}, {0x20, 0}, {0x44, 4}, {0x34, 4}, {0x4c, 4}}); add(0xa0, emitter, 8); add(0xa8, emitter, 0x10); add(0xb0, emitter, 0x28); add(0xb8, emitter, 0x18); add(0xc0, emitter, 0x20); }
        Obj t = type == 2 ? at<Obj>(emission, 8) : nullptr;
        if (t) {
            raw(t, {{0x78, 4}, {0x48, 12}, {0x74, 4}, {0x54, 4}, {0x10, 0}, {0x58, 4}});
            Obj size = at<Obj>(at<Obj>(t, 0x18), 8); hex(size + 16, 4); hex(t + 0x5c, 4); hex(size + 20, 4);
            raw(t, {{0x60, 4}, {0x20, 0}, {0x28, 0}}); hex(at<Obj>(t, 0x30) + 16, 16); raw(t, {{0x38, 0}, {0x40, 0}, {0x64, 16}});
            add(0xb8, t, 0x10); add(0xc0, t, 0x18); add(0xd0, t, 0x20); add(0xdc, t, 0x28); add(0xf0, t, 0x38); add(0xfc, t, 0x40); add(0x118, emission, 0x10);
        }
        printf(" children %d textures ", len(at<Obj>(n, 0x40)));
        if (t) { Obj used = at<Obj>(t, 8); for (int k = 0; k < len(used); k++) printf(k ? ",%d" : "%d", at<int>(at<Obj>(used, 8), 16 + 4 * k)); }
        printf("\n");
        if (t && sub > 2) {
            Obj s = at<Obj>(emission, sub == 3 ? 0x18 : sub == 4 ? 0x28 : 0x20), points = s ? at<Obj>(s, 8) : nullptr;
            printf("  shape ");
            if (sub == 4) { printf(" "); if (points) hex(points + 16, at<int>(points, 8)); else printf("none"); }
            else { floats(at<Obj>(points, 8) + 16, len(points) * (sub == 3 ? 4 : 2)); printf(" none"); }
            printf("\n");
        }
        curves(at<Obj>(n, 0x30));
        for (auto& [offset, v] : values) { printf("  value %x ", offset); value(v); }
        for (int k = 0; k < len(modifiers); k++) {
            Obj m = item(modifiers, k); int kind = m[0x40];
            printf("  modifier %d %d\n", kind, m[0x41]); curves(at<Obj>(m, 8));
            auto show = [&](const char* name, int field) { printf("  value %s ", name); value(at<Obj>(m, field)); };
            if ((kind >= 4 && kind <= 8) || kind == 10 || kind == 12) { show("0.0", 0x10); show("1.0", 0x20); }
            if (kind == 9) { show("0.0", 0x10); show("1.0", 0x18); show("2.0", 0x28); show("2.1", 0x30); }
            if (kind == 11) show("0.0", 0x38);
        }
        nodes(at<Obj>(n, 0x40));
    }
}

static void textures(Obj list) {
    for (int i = 0; i < len(list); i++) {
        Obj t = item(list, i), bytes = at<Obj>(t, 16), frames = at<Obj>(t, 8);
        printf("  texture %d %08x %08x ", at<int16_t>(t, 0x20), at<uint32_t>(t, 0x18), at<uint32_t>(t, 0x1c)); hex(bytes + 16, at<int>(bytes, 8));
        for (int k = 0; k < len(frames); k++) { printf(" |"); floats(item(frames, k) + 8, 7); }
        printf("\n");
    }
}
static void keys(Obj list) {
    for (int k = 0; k < len(list); k++) { Obj key = at<Obj>(list, 8) + 16 + 8 * k; printf(" %d:%08x", at<uint16_t>(key, 0), at<uint32_t>(key, 4)); }
    printf("\n");
}
static void trails(Obj list) {
    for (int i = 0; i < len(list); i++) {
        Obj t = item(list, i), used = at<Obj>(t, 0x18), points = at<Obj>(t, 0x48), shape = at<Obj>(t, 0x58), modifiers = at<Obj>(t, 0x68), sources = at<Obj>(t, 0x70);
        printf("  trail %s %s ", text(at<Obj>(t, 8)).c_str(), text(at<Obj>(t, 16)).c_str());
        raw(t, {{0xa4, 24}, {0xa0, 2}, {0x94, 2}, {0xa2, 2}, {0x96, 2}, {0x78, 12}, {0x98, 4}, {0x84, 4}}); printf(" ");
        raw(t, {{0x20, 0}, {0x28, 0}, {0x30, 0}, {0x38, 0}}); printf(" "); raw(t, {{0x8c, 8}, {0x9c, 2}}); printf(" "); hex(t + 0x9e, 2); printf(" textures ");
        for (int k = 0; k < len(used); k++) printf(k ? ",%d" : "%d", at<int>(at<Obj>(used, 8), 16 + 4 * k));
        printf("\n  points"); floats(at<Obj>(points, 8) + 16, len(points) * 4);
        printf(" shape %08x", at<uint32_t>(t, 0x88)); floats(at<Obj>(shape, 8) + 16, len(shape) * 2); printf("\n");
        auto curves = [](Obj list) { for (int k = 0; k < len(list); k++) { Obj c = item(list, k); printf("  curve %d %d %d %d %d %d", c[0x12], c[0x16], at<uint16_t>(c, 16), c[0x13], c[0x14], c[0x15] != 0); keys(at<Obj>(c, 8)); } };
        auto show = [&](const char* name, Obj v) {
            int source = -1;
            for (int k = 0; k < at<int>(sources, 56); k++) { Obj entry = at<Obj>(sources, 16) + 16 + 24 * k; if (at<Obj>(entry, 0) == v) source = entry[16]; }
            printf("  value %s %d ", name, source); value(v);
        };
        curves(at<Obj>(t, 0x60));
        show("78", at<Obj>(t, 0x20)); show("84", at<Obj>(t, 0x28)); show("88", at<Obj>(t, 0x30)); show("94", at<Obj>(t, 0x38)); show("98", at<Obj>(t, 0x40));
        for (int k = 0; k < len(modifiers); k++) {
            Obj m = item(modifiers, k); int kind = m[0x38];
            printf("  modifier %d %d\n", kind, m[0x39]); curves(at<Obj>(m, 8));
            if (kind >= 2 && kind <= 5) { show("0.0", at<Obj>(m, 0x10)); show("1.0", at<Obj>(m, 0x18)); }
            if (kind == 7) { show("1.0", at<Obj>(m, 0x20)); show("2.0", at<Obj>(m, 0x28)); show("2.1", at<Obj>(m, 0x30)); }
        }
    }
}

static void strings(const char* name, Obj list) { printf("%s", name); for (int i = 0; i < len(list); i++) printf(" %s", text(item(list, i)).c_str()); }
static void script(Obj s) {
    auto str = [](Obj o, int field) { return text(at<Obj>(o, field)); };
    Obj anchors = at<Obj>(s, 0x10), common = at<Obj>(s, 0x40), bones = at<Obj>(s, 0x48), parents = at<Obj>(s, 0x50), items = at<Obj>(s, 0x58);
    printf("  script %s %d %d %d %08x %s %s %s %s\n  anchors", str(s, 8).c_str(), at<int>(s, 0x68), at<int>(s, 0x6c), s[0x74], at<uint32_t>(s, 0x70), str(s, 0x20).c_str(), str(s, 0x28).c_str(), str(s, 0x30).c_str(), str(s, 0x38).c_str());
    for (int i = 0; i < len(anchors); i++) printf(" %d:%d", at<int>(at<Obj>(anchors, 8), 16 + 8 * i), at<int>(at<Obj>(anchors, 8), 20 + 8 * i));
    strings(" eepks", at<Obj>(s, 0x18)); strings(" notes", at<Obj>(s, 0x60)); printf("\n  common");
    for (int i = 0; i < at<int>(common, 56); i++) { Obj e = at<Obj>(common, 16) + 16 + 24 * i; printf(" %d=%s", at<int>(e, 16), str(e, 0).c_str()); }
    printf(" skeleton");
    for (int i = 0; i < len(bones); i++) printf(" %s:%d", text(item(bones, i)).c_str(), at<int>(at<Obj>(parents, 8), 16 + 4 * i));
    printf("\n");
    for (int i = 0; i < len(items); i++) {
        Obj m = item(items, i), bac = at<Obj>(m, 0x28);
        printf("  item %s %d %d %d %d %s %d %s %s ", str(m, 8).c_str(), at<int>(m, 0x38), at<int>(m, 0x3c), at<int>(m, 0x40), at<int>(m, 0x44), str(m, 0x10).c_str(), at<int>(m, 0x48), str(m, 0x18).c_str(), str(m, 0x20).c_str());
        if (bac) { printf("x"); hex(bac + 16, at<int>(bac, 8)); } else printf("none");
        printf(" %s %d %d %d %d %d %d", str(m, 0x30).c_str(), m[0x6c], at<int>(m, 0x5c), at<int>(m, 0x60), at<int>(m, 0x64), at<int>(m, 0x50), at<int>(m, 0x54));
        floats(m + 0x68, 1); floats(m + 0x4c, 1); floats(m + 0x58, 1); floats(m + 0x70, 9); printf("\n");
    }
}

static void loose(uint8_t* dll, const char* path, const std::string& ext) {
    std::ifstream f(path, std::ios::binary);
    std::vector<char> raw((std::istreambuf_iterator<char>(f)), {});
    std::vector<uint64_t> block(raw.size() / 8 + 5); // one spare word in front, where .NET keeps the object header
    uint8_t* bytes = (uint8_t*)&block[1]; // a byte[] that lives outside the .NET heap
    *(void**)bytes = dll + 0x1f7160; *(int*)(bytes + 8) = (int)raw.size(); memcpy(bytes + 16, raw.data(), raw.size());
    auto parse = [&](size_t address) { return ((Obj(*)(Obj))(dll + address))(bytes); };
    if (ext == ".emb") {
        Obj list = at<Obj>(parse(0xc240), 8);
        for (int i = 0; i < len(list); i++) { Obj e = item(list, i), d = at<Obj>(e, 16); printf("  %s %d:%08x\n", text(at<Obj>(e, 8)).c_str(), at<int>(d, 8), fnv(d + 16, at<int>(d, 8))); }
    } else if (ext == ".emm") {
        Obj map = parse(0x2bc0);
        for (int i = 0; i < at<int>(map, 56); i++) {
            Obj e = at<Obj>(map, 16) + 16 + 24 * i, m = at<Obj>(e, 8), values = at<Obj>(m, 16);
            printf("  %s %s", text(at<Obj>(e, 0)).c_str(), text(at<Obj>(m, 8)).c_str());
            for (int k = 0; k < at<int>(values, 56); k++) { Obj p = at<Obj>(values, 16) + 16 + 24 * k; printf(" %s=%08x", text(at<Obj>(p, 0)).c_str(), at<uint32_t>(p, 16)); }
            printf("\n");
        }
    } else if (ext == ".ema") {
        Obj bank = parse(0x3b740), animations = at<Obj>(bank, 16);
        printf("  version %d type %d\n", at<int>(bank, 0x18), at<uint16_t>(bank, 0x28));
        if (at<Obj>(bank, 8)) skeleton(at<Obj>(bank, 8));
        for (int i = 0; i < len(animations); i++) {
            Obj a = item(animations, i), tracks = at<Obj>(a, 16);
            printf("  animation %d %s\n", at<int>(a, 0x18), text(at<Obj>(a, 8)).c_str());
            for (int k = 0; k < len(tracks); k++) {
                Obj t = item(tracks, k), curves = at<Obj>(t, 16); printf("  track %s\n", text(at<Obj>(t, 8)).c_str());
                for (int n = 0; n < len(curves); n++) {
                    Obj u = item(curves, n), keys = at<Obj>(u, 8);
                    printf("  curve %d %d %02x", u[0x10], u[0x11], u[0x17] | u[0x16] << 1 | u[0x12] << 2 | u[0x13] << 3 | u[0x14] << 4 | u[0x15] << 5);
                    for (int q = 0; q < at<int>(keys, 8); q++) { Obj key = keys + 16 + 20 * q; printf(" %d:%08x:%02x:%08x:%08x", at<uint16_t>(key, 0), at<uint32_t>(key, 4), key[8], at<uint32_t>(key, 12), at<uint32_t>(key, 16)); }
                    printf("\n");
                }
            }
        }
    } else if (ext == ".emo") {
        Obj model = parse(0x39900), parts = at<Obj>(model, 8);
        printf("  version %d\n", at<int>(model, 0x20)); skeleton(at<Obj>(model, 16));
        for (int i = 0; i < len(parts); i++) {
            Obj p = item(parts, i), bone = at<Obj>(p, 16), sets = at<Obj>(p, 24);
            printf("  part %s %s\n", text(at<Obj>(p, 8)).c_str(), bone ? text(at<Obj>(bone, 8)).c_str() : "null");
            for (int k = 0; k < len(sets); k++) { Obj meshes = at<Obj>(item(sets, k), 8); for (int n = 0; n < len(meshes); n++) mesh(item(meshes, n)); }
        }
    } else if (ext == ".emp") {
        Obj file = parse(0x87e0);
        printf("  version %d\n", at<uint16_t>(file, 0x28));
        textures(at<Obj>(file, 16));
        nodes(at<Obj>(file, 8));
    } else if (ext == ".json") {
        script(parse(0x4ad00));
    } else if (ext == ".etr") {
        Obj file = parse(0x2f000);
        printf("  version %d\n", at<int>(file, 0x18));
        textures(at<Obj>(file, 16)); trails(at<Obj>(file, 8));
    } else if (ext == ".bsa") {
        timeline(at<Obj>(parse(0x238a0), 8));
    } else {
        Obj list = parse(0x48a0), containers = at<Obj>(list, 8), effects = at<Obj>(list, 16);
        printf("  version %d\n", at<int>(list, 0x1c));
        for (int i = 0; i < len(containers); i++) {
            Obj c = item(containers, i), shared = at<Obj>(c, 16), assets = at<Obj>(c, 24);
            printf("  container %d", at<uint16_t>(c, 0x2c)); for (int k = 0; k < 3; k++) printf(" %s", text(at<Obj>(shared, 16 + 8 * k)).c_str()); printf("\n");
            for (int k = 0; k < len(assets); k++) { Obj files = at<Obj>(item(assets, k), 8); printf("  asset"); for (int n = 0; n < len(files); n++) printf(" %s", text(item(files, n)).c_str()); printf("\n"); }
        }
        for (int i = 0; i < len(effects); i++) {
            Obj e = item(effects, i), parts = at<Obj>(e, 16);
            printf("  effect %d %d\n", at<uint16_t>(e, 0x18), at<uint16_t>(e, 0x1a));
            for (int k = 0; k < len(parts); k++) { Obj p = item(parts, k); printf("  part %d %d %s\n", at<uint16_t>(p, 0x5c), at<uint16_t>(p, 0x5e), text(at<Obj>(p, 8)).c_str()); }
        }
    }
}

static void pose(float* m, int t, int bone) {
    for (int i = 0; i < 16; i++) m[i] = i % 4 == 3 ? i / 15 : ((i * 7 + t * 3 + bone * 5) % 11 - 5) / (i < 12 ? 4.f : 1.f);
}

// Prints the living nodes below one node of a particle system.
static void tree(uint8_t* parent, int indent, bool detail) {
    auto at = [](uint8_t* o, int offset) { return *(uint8_t**)(o + offset); };
    uint8_t* list = at(parent, 0x18);
    for (int i = 0; i < *(int*)(list + 0x10); i++) {
        uint8_t *p = at(at(list, 8), 16 + i * 8), *node = at(p, 0x10);
        auto print = [&](uint8_t* o, int offset, int count) { for (int z = 0; z < count; z++) printf(" %.3f", *(float*)(o + offset + z * 4)); };
        printf("%*s%d.%d %d", indent, "", node[0x80], node[0x81], p[0x66]); print(p, 0x5c, 2); print(p, 0x68, 3); printf("\n");
        if (detail) {
            printf("%*sat", indent, ""); print(p, 0xf4, 16); print(p, 0x74, 16); print(p, 0x1b4, 16); printf("\n");
            if (node[0x80] == 2) {
                printf("%*slook %d %d", indent, "", p[0x240], node[0x81] == 3 ? *(int*)(p + 0x258) : 0);
                print(p, 0x58, 1); print(p, 0x228, 3); print(p, 0x234, 3); print(at(p, 0x200), 16, 4); print(at(p, 0x208), 16, 4); print(at(p, 0x1f8), 0x14, 5); printf("\n");
            }
        }
        tree(p, indent + 1, detail);
    }
}

// Prints projectiles and the ones they started.
static void shots(uint8_t* list, int indent) {
    auto at = [](uint8_t* o, int offset) { return *(uint8_t**)(o + offset); };
    for (int i = 0; i < *(int*)(list + 0x10); i++) {
        uint8_t* p = at(at(list, 8), 16 + i * 8);
        printf("%*sshot %d %d %d %d %.3f", indent, "", *(int*)(at(p, 0x18) + 0x88), p[0x72], *(int*)(p + 0x64), *(int*)(at(p, 0x48) + 0x10), *(float*)(p + 0x6c));
        for (int z = 0; z < 32; z++) printf(" %.3f", *(float*)(p + (z < 16 ? 0x138 : 0x178 - 64) + z * 4));
        printf("\n");
        shots(at(p, 0x50), indent + 1);
    }
}

// Prints every playing part. A run handle is a key in a dictionary that the DLL keeps in a static object.
static void parts(uint8_t* dll, void* handle, bool points_too) {
    auto at = [](uint8_t* o, int offset) { return *(uint8_t**)(o + offset); };
    uint8_t *entries = at(at(at(dll, 0x258668), 8), 0x10), *host = nullptr;
    for (int i = 0; i < *(int*)(entries + 8); i++) if (uint8_t* e = entries + 16 + i * 24; at(e, 8) == handle) host = at(e, 0);
    uint8_t *run = at(host, 0x10), *system = at(run, 0x50), *effects = at(run, 0x30), *impacts = at(run, 0x38), *carried = at(system, 0x20);
    shots(at(system, 0x18), 3);
    int first = *(int*)(effects + 0x10), second = first + *(int*)(impacts + 0x10), all = second + *(int*)(carried + 0x10);
    for (int i = 0; i < all; i++) {
        uint8_t* list = at(i < first ? at(at(at(effects, 8), 16 + i * 8), 8) : i < second ? at(at(impacts, 8), 16 + (i - first) * 24) : at(at(carried, 8), 16 + (i - second) * 8), 0x18);
        for (int k = 0; k < *(int*)(list + 0x10); k++) {
            uint8_t* part = at(at(list, 8), 16 + k * 8);
            int type = *(uint16_t*)(at(part, 8) + 0x5e); bool light = type == 3, trail = type == 2, particles = type == 1;
            auto print = [&](int offset, int count) { for (int z = 0; z < count; z++) printf(" %.3f", *(float*)(part + offset + z * 4)); };
            printf("   %s %d%d", light ? "light" : trail ? "trail" : particles ? "particles" : "model", part[0x32], part[0x33]);
            print(0x28, 1); print(0x144, 16);
            if (trail) print(0x24, 1); else if (particles) { print(0x24, 1); print(0x1bc, 16); } else if (light) { print(0x190, 1); print(0x1a4, 4); print(0x194, 2); } else { print(0x184, 1); print(0x1c8, 16); }
            printf("\n");
            if (type == 0 && part[0x32] && points_too) {
                uint8_t *pose = at(part, 0x190), *world = at(pose, 0x38), *skin = at(pose, 0x40), *looks = at(part, 0x1b0);
                auto numbers = [](uint8_t* o, int count) { for (int z = 0; z < count; z++) printf(" %.3f", *(float*)(o + 16 + z * 4)); };
                for (int n = 0; n < *(int*)(world + 8); n++) { printf("    bone"); numbers(world + n * 64, 16); numbers(skin + n * 64, 16); printf("\n"); }
                for (int n = 0; n < *(int*)(looks + 0x38); n++) { uint8_t* look = at(at(looks, 0x10), 16 + n * 24 + 8); printf("    material"); numbers(look, 18); numbers(look + 80, 2); printf("\n"); }
            }
            if (particles) tree(at(part, 0x1a0), 4, points_too);
            uint8_t* ribbons = trail ? at(part, 0x190) : nullptr;
            for (int n = 0; trail && n < *(int*)(ribbons + 8); n++) {
                uint8_t *ribbon = at(ribbons, 16 + n * 8), *points = at(ribbon, 8), *used = at(ribbon, 0x18), *last = nullptr;
                printf("    ribbon %d %.3f", *(int*)(points + 0x10), *(float*)(ribbon + 0x38));
                for (int i = 0; i < 4; i++) printf(" %.3f", used[16 + i / 2] ? *(float*)(at(at(ribbon, 0x10), 16 + i / 2 * 8) + 16 + i % 2 * 4) : 0.f);
                printf("\n");
                for (int i = 0; points_too && i < *(int*)(points + 0x10); i++) {
                    last = at(at(points, 8), 16 + i * 8); auto f = [&](int offset) { return *(float*)(last + offset); };
                    printf("     %08x %08x %d %.3f %.3f %.3f %.3f %.3f\n", *(uint32_t*)(last + 0x5c), *(uint32_t*)(last + 0x60), last[0x18], f(8), f(0x10), f(0x14), f(0x1c), f(0x4c));
                }
                if (last) { printf("    "); for (int i = 0; i < 16; i++) printf(" %.3f", *(float*)(last + 0x1c + i * 4)); printf("\n"); }
            }
        }
    }
}

// Prints the commands of one xv2fx_draw as EffectSamples.cs does.
static void view(float* m, int t, int step) { for (int i = 0; i < 16; i++) m[i] = ((i * 5 + t * step) % 13 - 6) / 4.f; }
static std::string numbers(const void* p, int n) { std::string s; char b[64]; for (int i = 0; i < n; i++) { snprintf(b, sizeof b, " %.3f", ((const float*)p)[i]); s += b; } return s; }
static void commands(decltype(&xv2fx_command) command, Xv2FxRun run, int count) {
    printf("  draw %d\n", count);
    std::map<std::string, std::string> before;
    auto changed = [&](std::string name, std::string text) { auto& old = before[name]; if (old != text) printf("    %s%s\n", name.c_str(), text.c_str()); old = text; };
    for (int k = 0; k < count; k++) {
        Xv2FxCommand c; if (!command(run, k, &c)) { printf("   none\n"); continue; }
        auto list = [](const int32_t* p, int n) { for (int i = 0; i < n; i++) printf(i ? ",%d" : " %d", p[i]); if (!n) printf(" "); };
        printf("   command %d", c.program); list(c.textures, 16); list(c.samplers, 16);
        for (uint8_t s : c.state) printf(" %d", s);
        list(c.indices, c.indexCount); printf("%s\n", numbers(c.world, 16).c_str());
        for (int i = 0; i < 9; i++) {
            changed("vs" + std::to_string(i), c.constantsA[i] ? numbers(c.constantsA[i], c.constantsASize[i] / 4) : " none");
            float whole[4]; if (i == 8) for (int z = 0; z < 4; z++) whole[z] = (float)((const int32_t*)c.constantsB[i])[z];
            changed("ps" + std::to_string(i), c.constantsB[i] ? numbers(i == 8 ? whole : c.constantsB[i], c.constantsBSize[i] / 4) : " none");
        }
        changed("vertices", numbers(c.vertices, c.vertexCount * 17));
    }
}

int main(int c, char** v) {
    HMODULE m = LoadLibraryA(v[1]); if (!m) return 1;
#define F(n) auto n = (decltype(&xv2fx_##n))GetProcAddress(m, "xv2fx_" #n)
    F(open); F(program_count); F(program); F(texture_count); F(texture); F(last_error); F(close); F(start); F(stop); F(event); F(step); F(run_info); F(draw); F(command);
    for (int i = 2; i < c; i++) {
        std::string s = v[i]; s = s.substr(s.find_last_of("\\/") + 1);
        std::string ext = s.substr(s.find('.'));
        if (ext != ".xv2pack") {
            open("none"); // starts the .NET runtime on this thread
            printf("%s:\n", s.c_str()); fflush(stdout); loose((uint8_t*)m, v[i], ext); printf("done\n"); fflush(stdout); continue;
        }
        s = s.substr(0, s.find('.'));
        Xv2FxPack p = open(v[i]);
        if (!p) { char b[8192] = {}; last_error(b, sizeof b); printf("%s: rejected (%s)\n", s.c_str(), b); }
        else if (s.rfind("eepk_", 0) == 0) {
            // Bad files inside a pack do not fail xv2fx_open; they are listed in xv2fx_last_error.
            char b[600] = {}; last_error(b, sizeof b);
            for (char* q = b; *q; q++) if (*q == '\r' || *q == '\n') *q = ' ';
            if (strstr(b, "fx.eepk:")) printf("%s: rejected (%s)\n", s.c_str(), b);
            else printf("%s: ok programs=%d textures=%d\n", s.c_str(), program_count(p), texture_count(p));
            close(p);
        }
        else {
            printf("%s: ok programs=%d textures=%d ", s.c_str(), program_count(p), texture_count(p));
            for (int k = 0; k < program_count(p); k++) {
                const void *a, *d; int32_t x, y; program(p, k, &a, &x, &d, &y); if (k) printf(" ");
                for (int j = 0; j < x; j++) printf("%02X", ((const uint8_t*)a)[j]); printf("/");
                for (int j = 0; j < y; j++) printf("%02X", ((const uint8_t*)d)[j]);
            }
            printf("\n");
            if (s.rfind("run_", 0) == 0) {
                Xv2FxRun run = start(p, 1);
                for (int t = 0; t < 120; t++) {
                    if (t % 7 == 0) event(run, t / 7 % 4);
                    step(run, t % 11 == 10 ? 12.5f : t % 13 == 0 ? -1 : 0.25f + t % 3 * 0.75f, nullptr, 0, nullptr, nullptr);
                    char b[8192] = {}; run_info(run, b, sizeof b); printf("  %s\n", b);
                }
                stop(run);
            }
            if (bool drawn = s.rfind("draw_", 0) == 0; drawn || s.rfind("play_", 0) == 0) {
                // The same calls as in EffectSamples.cs.
                static const char* bones[] = {"b_Head", "b_r_arm2", "b_R_Hand", "b_l_leg2", "b_L_Foot", "b_C_Spine"};
                Xv2FxRun run = start(p, 5);
                for (int t = 0; t < 150; t++) {
                    if (t % 9 == 0) event(run, t / 9 % 4);
                    Xv2FxActor actors[6] = {}; float base[16]; int n = 0;
                    for (int k = t / 25 % 2; k < 6; k++) { strcpy(actors[n].name, bones[k]); pose(actors[n++].transform, t, k); }
                    pose(base, t, 9);
                    float target[3] = {t / 6 % 9 - 4.f, t / 20 % 5 * 1.f, t / 4 % 7 * 2 - 6.f};
                    if (t % 10 != 9) step(run, t % 4 == 3 ? 2 : 1, actors, n, base, target); else step(run, t % 4 == 3 ? 2 : 1, nullptr, 0, nullptr, nullptr);
                    char b[8192] = {}; run_info(run, b, sizeof b); printf("  %s\n", b);
                    if (!drawn) { parts((uint8_t*)m, run, t % 5 == 0); continue; }
                    if (t % 10) continue;
                    float projection[16], look[16], camera[3] = {t % 7 * 1.f, 1, -t % 9 * 1.f};
                    view(projection, t, 7); view(look, t, 3); for (int i = 0; i < 4; i++) look[i * 4 + 3] = i == 3;
                    commands(command, run, draw(run, projection, look, t % 20 ? nullptr : camera));
                }
                stop(run);
            }
            if (s == "textures") for (int k = 0; k < texture_count(p); k++) {
                int32_t f, w, h, n, size[16]; const void* lv[16];
                if (!texture(p, k, &f, &w, &h, &n, lv, size)) { printf("  none\n"); continue; }
                printf("  format=%d %dx%d levels=%d", f, w, h, n);
                for (int j = 0; j < n && j < 16; j++) { uint32_t q = 2166136261u; for (int z = 0; z < size[j]; z++) q = (q ^ ((const uint8_t*)lv[j])[z]) * 16777619u; printf(" %d:%08x", size[j], q); }
                printf("\n");
            }
            close(p);
        }
        fflush(stdout);
    }
    return 0;
}
