// The game's own kind of model: the .spr, which is lists of named things, for reading and changing, and its pictures.
#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <functional>
#include <list>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "other_model.h"
#include "ps3_files.h"

namespace rb2::modloader {

struct Structure {
    using Entry = std::array<uint32_t, 8>;  // kind, number, name, place, size, rows, place of the rows, 0
    struct Type {
        std::array<uint32_t, 3> head;
        std::vector<Entry> entries;
    };
    std::array<uint32_t, 16> head{};
    std::vector<Type> types;
    Bytes names, data;

    Structure() = default;
    explicit Structure(const Bytes& file) {
        const auto wrong = [] { return std::runtime_error("the model that it goes with cannot be read"); };
        for (size_t i = 0; i < head.size(); ++i) head[i] = read_u32(file, i * 4);
        const uint64_t names_at = 64ull + head[5], entries_at = names_at + head[6], data_at = entries_at + head[7];
        if (file.size() < 64 || std::memcmp(file.data(), "SPR3", 4) != 0 || data_at > file.size() || head[2] > head[5] / 12) throw wrong();
        size_t entry = entries_at;
        for (uint32_t i = 0; i < head[2]; ++i) {
            Type type{{read_u32(file, 64 + i * 12), read_u32(file, 68 + i * 12), read_u32(file, 72 + i * 12)}, {}};
            if (type.head[2] > (data_at - entry) / 32) throw wrong();
            for (uint32_t n = 0; n < type.head[2]; ++n, entry += 32) {
                Entry& e = type.entries.emplace_back();
                for (size_t w = 0; w < e.size(); ++w) e[w] = read_u32(file, entry + w * 4);
            }
            types.push_back(std::move(type));
        }
        names.assign(file.begin() + ptrdiff_t(names_at), file.begin() + ptrdiff_t(entries_at));
        names.push_back(0);
        data.assign(file.begin() + ptrdiff_t(data_at), file.end());
    }

    static uint32_t tag(const char* text) { return uint32_t(text[0]) << 24 | uint32_t(text[1]) << 16 | uint32_t(text[2]) << 8 | uint32_t(text[3]); }
    std::vector<Entry>& all(const char* kind) {
        const auto type = std::ranges::find(types, tag(kind), [](const Type& t) { return t.head[0]; });
        if (type == types.end()) throw std::runtime_error(std::string("the model that it goes with has no ") + kind);
        return type->entries;
    }
    std::string text(uint32_t at) const {
        const auto from = names.begin() + ptrdiff_t(std::min<size_t>(at, names.size()));
        return {from, std::find(from, names.end(), 0)};
    }
    uint32_t name(const std::string& text) {
        const auto [known, added] = own_names_.try_emplace(text, uint32_t(names.size()));
        if (added) names.insert(names.end(), text.begin(), text.end()), names.push_back(0);
        return known->second;
    }
    uint32_t get(size_t at) const {
        if (at + 4 > data.size()) throw std::runtime_error("the model that it goes with ends too early");
        return read_u32(data, at);
    }
    void set(size_t at, uint32_t value) { get(at), write_u32(data, at, value); }
    float number(size_t at) const { return std::bit_cast<float>(get(at)); }
    uint32_t add(const std::vector<uint32_t>& words) {
        data.resize((data.size() + 15) & ~size_t(15));
        const uint32_t at = uint32_t(data.size());
        for (const uint32_t word : words) data.resize(data.size() + 4), write_u32(data, data.size() - 4, word);
        return at;
    }
    std::vector<uint32_t> words(uint32_t at, uint32_t size) const {
        std::vector<uint32_t> out;
        for (uint32_t i = 0; i + 4 <= size; i += 4) out.push_back(get(size_t(at) + i));
        return out;
    }

    Bytes write() {
        while (names.size() % 16) names.push_back(0);
        Bytes entries, list;
        const auto put = [](Bytes& out, uint32_t word) { out.resize(out.size() + 4), write_u32(out, out.size() - 4, word); };
        for (Type& type : types) {
            for (const uint32_t word : {type.head[0], type.head[1], uint32_t(type.entries.size())}) put(list, word);
            for (uint32_t i = 0; i < type.entries.size(); ++i) {
                type.entries[i][1] = i;
                for (const uint32_t word : type.entries[i]) put(entries, word);
            }
        }
        while (list.size() % 16) list.push_back(0);
        head[2] = uint32_t(types.size()), head[5] = uint32_t(list.size()), head[6] = uint32_t(names.size()), head[7] = uint32_t(entries.size()), head[8] = uint32_t(data.size());
        Bytes out;
        for (const uint32_t word : head) put(out, word);
        for (const Bytes* part : {&list, &names, &entries, &data}) out.insert(out.end(), part->begin(), part->end());
        return out;
    }

private:
    std::map<std::string, uint32_t> own_names_;
};

// A picture in the form that the game's own models have, before its pixels are put in the order of the Xbox 360.
struct Pictures {
    Structure list;
    Bytes pixels;

    Pictures() {
        std::memcpy(&list.head[0], "PRPS", 4);
        if constexpr (std::endian::native == std::endian::big) list.head[0] = Structure::tag("SPRP");
        list.types.push_back({{Structure::tag("TX2D"), 0x10002, 0}, {}});
    }
    // `clear`: its alpha says what can be seen through it.
    void add(const std::string& name, uint32_t width, uint32_t height, uint32_t format, bool clear, const std::vector<std::span<const uint8_t>>& sizes) {
        const uint32_t start = uint32_t(pixels.size());
        for (const auto& size : sizes) pixels.insert(pixels.end(), size.begin(), size.end());
        const uint32_t at = list.add({clear ? 0x22u : 2u, start, 0, uint32_t(pixels.size()) - start, width << 16 | height, 0x10000 | uint32_t(sizes.size()), 0, 0xa7280a80, format << 24});
        list.types[0].entries.push_back({Structure::tag("TX2D"), 0, list.name(name), at, 36, 0, 0, 0});
    }
};

// Of all pictures of a model together: the game's largest have 8.3 MB.
constexpr size_t kMostPixels = 8 << 20;
// shortcut: its largest models have 4 MB of vertices; more than 8 MB is refused.
constexpr size_t kMostVertexBytes = 8 << 20;

// Makes a picture DXT1 or DXT5 with what its alpha is for in mind; the new pixels are kept in `made`. Leaves out sizes above 2048.
void make_dxt(Picture& picture, std::list<Bytes>& made);
// Leaves the largest sizes of the largest pictures out until all fit into `most` bytes. Throws std::runtime_error if they never do.
void make_fit(std::vector<Picture>& pictures, size_t most);

// Drops the pixels of pictures without `keep(name, format)`: a small one that stays stands in for them. Throws if there is none.
void keep_pictures(Structure& game, Bytes& pixels, const std::function<bool(const std::string&, uint32_t)>& keep);
void add_pictures(Structure& game, Bytes& pixels, Pictures& pictures);

// Half as wide and high: `width` and `height` are those of the result. Four numbers for each pixel.
Bytes halved(const Bytes& pixels, uint32_t width, uint32_t height);

// The scene: where the game finds what to draw. Throws std::runtime_error without one.
class Scene {
public:
    explicit Scene(Structure& game);
    // What a mesh that is drawn uses: the name of its material, 0, how many pictures, and three words for each. Empty if there is no such mesh.
    std::vector<uint32_t> uses_of(const std::string& mesh) const;
    void set_uses(const std::string& mesh, const std::vector<uint32_t>& uses);
    // Adds a mesh: `vbuf` is what the game knows about its vertices, `low` and `high` where they are, `uses` as above.
    void add(const std::string& name, const std::vector<uint32_t>& vbuf, const Vec& low, const Vec& high, const std::vector<uint32_t>& uses);
    // The added ones are drawn first, or behind the others.
    void write(bool first);

private:
    std::optional<size_t> material_row(const std::string& mesh) const;

    Structure& game_;
    size_t nodes_ = 0;
    std::vector<uint32_t> old_, added_, shape_rows_;
    uint32_t root_ = 0;
};

// The two kinds of file that only change how the game's own model looks.
std::vector<std::string> add_sz_look(const Bytes& file, Structure& game, Bytes& pixels);
std::vector<std::string> add_fur(const Bytes& file, Structure& game, Bytes& vertices, Bytes& pixels);

// Where the game's bones are at rest.
std::vector<Matrix> rest_of(Structure& game);

}  // namespace rb2::modloader
