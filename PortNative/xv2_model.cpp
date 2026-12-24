#include "xv2_model.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <unordered_map>

#include "little_reader.h"
#include "paths.h"
#include "ps3_convert.h"
#include "ps3_files.h"

namespace rb2::modloader {
namespace {

using Matrix = std::array<float, 16>;  // for row vectors, as in both games
using Vec = std::array<float, 3>;
constexpr uint32_t kNoBone = ~0u;
// shortcut: the game's largest models have 4 MB of vertices and 8.3 MB of pictures; more than 8 MB of vertices is refused, larger pictures are made smaller.
constexpr size_t kMostVertexBytes = 8 << 20, kMostPixels = 8 << 20;
// The console draws at most 65535 corners at once, and a triangle needs up to 6 in a strip.
constexpr size_t kMostTogether = 65535 / 6 * 3;

// ---- the .xv2char, in the order of the original's reader ----

struct Picture {
    uint32_t width = 0, height = 0, format = 0;  // 8: DXT1, 24: DXT5, 0: none that can be shown
    std::vector<std::span<const uint8_t>> sizes;
};
struct Material {
    bool outline = false, both_sides = false, palette = false;
    int32_t picture = -1;
    std::array<float, 2> scale{1, 1};
};
struct Source {
    struct Bone {
        uint32_t parent, node;
        Matrix node_at_rest;  // where the game's bone is in the space of this model
    };
    struct Submesh {
        uint32_t first, count;
        std::vector<uint16_t> bones;
    };
    struct Part {
        uint32_t material, first, count;
    };
    std::vector<Bone> bones;
    const uint8_t* vertices = nullptr;
    uint32_t vertex_count = 0;
    std::vector<uint32_t> indices;
    std::vector<Part> parts;
    std::vector<Submesh> submeshes;
    std::vector<Material> materials;
    std::vector<Picture> pictures;
};
constexpr size_t kName = 64, kVertex = 60;

std::string name_in(LittleReader& in) {
    const std::string text = in.text(kName);
    return text.substr(0, text.find('\0'));
}

Matrix matrix_in(LittleReader& in) {
    Matrix m;
    for (float& number : m) number = in.number();
    return m;
}

Picture picture_of(const uint8_t* data, size_t size) {
    Picture picture;
    const auto word = [&](size_t at) {
        uint32_t value = 0;
        if (at + 4 <= size) std::memcpy(&value, data + at, 4);
        return value;
    };
    constexpr uint32_t kDds = 0x20534444, kDxt1 = 0x31545844, kDxt5 = 0x35545844, kDx10 = 0x30315844;
    if (size < 128 || word(0) != kDds) return picture;
    uint32_t width = word(16), height = word(12), left = std::clamp(word(28), 1u, 16u);
    size_t at = 128;
    uint32_t kind = word(84);
    if (kind == kDx10) kind = word(128) == 71 || word(128) == 72 ? kDxt1 : word(128) == 77 || word(128) == 78 ? kDxt5 : 0, at = 148;
    if ((kind != kDxt1 && kind != kDxt5) || !std::has_single_bit(width) || !std::has_single_bit(height) || std::max(width, height) > 8192) return picture;
    // shortcut: pictures in BC7 or without compression are not shown, for that they would have to be compressed again; if a real file has them.
    for (; left && width && height; --left, width = std::max(width / 2, 1u), height = std::max(height / 2, 1u)) {
        const size_t bytes = size_t((width + 3) / 4) * ((height + 3) / 4) * (kind == kDxt1 ? 8 : 16);
        if (at > size || bytes > size - at) break;
        if (picture.sizes.empty()) picture.width = width, picture.height = height;
        picture.sizes.emplace_back(data + at, bytes);
        at += bytes;
        if (width == 1 && height == 1) break;
    }
    if (!picture.sizes.empty()) picture.format = kind == kDxt1 ? 8 : 24;
    return picture;
}

Source read(const Bytes& file) {
    LittleReader in(file);
    if (in.text(4) != "XV2H") throw std::runtime_error("it is not an .xv2char");
    if (const uint32_t version = in.take<uint32_t>(); version != 1) throw std::runtime_error("it has version " + std::to_string(version) + ", not 1");
    Source model;
    const uint32_t bones = in.count(4096, kName + 136), vertices = in.count(1 << 22, kVertex), indices = in.count(1 << 24, 4), parts = in.count(4096, kName + 20),
                   submeshes = in.count(1 << 16, 60), materials = in.count(4096, 2 * kName + 20), programs = in.count(4096, 12), pictures = in.count(4096, 4);
    for (uint32_t i = 0; i < bones; ++i) {
        name_in(in);
        const uint32_t parent = in.take<uint32_t>(), node = in.take<uint32_t>();
        matrix_in(in);  // its own place, which only the bones need that the game's skeleton does not have
        model.bones.push_back({parent < bones ? parent : kNoBone, node, matrix_in(in)});
    }
    model.vertices = in.bytes(size_t(vertices) * kVertex), model.vertex_count = vertices;
    for (uint32_t i = 0; i < indices; ++i)
        if (model.indices.push_back(in.take<uint32_t>()); model.indices.back() >= vertices) throw std::runtime_error("it needs a vertex that is not there");
    for (uint32_t i = 0; i < parts; ++i) {
        name_in(in);
        const uint32_t material = in.take<uint32_t>();
        in.bytes(8);
        const uint32_t first = in.take<uint32_t>(), count = in.take<uint32_t>();
        if (material >= materials || first > submeshes || count > submeshes - first) throw std::runtime_error("a part of it needs something that is not there");
        model.parts.push_back({material, first, count});
    }
    for (uint32_t i = 0; i < submeshes; ++i) {
        Source::Submesh mesh{in.take<uint32_t>(), in.take<uint32_t>(), {}};
        const uint32_t used = in.take<uint32_t>();
        if (mesh.first > indices || mesh.count > indices - mesh.first || used > 24) throw std::runtime_error("a mesh of it needs something that is not there");
        for (uint32_t n = 0; n < 24; ++n)
            if (const uint16_t bone = in.take<uint16_t>(); n < used)
                if (mesh.bones.push_back(bone); bone >= bones) throw std::runtime_error("a mesh of it needs a bone that is not there");
        model.submeshes.push_back(std::move(mesh));
    }
    for (uint32_t i = 0; i < materials; ++i) {
        Material material;
        material.outline = lower(name_in(in)).contains("outline");
        name_in(in);   // of its shader
        in.bytes(8);   // which programs
        material.palette = in.take<int32_t>() >= 0;
        for (uint32_t left = in.count(4096, kName + 4); left; --left) {
            const std::string name = name_in(in);
            if (const float value = in.number(); (name == "BackFace" || name == "TwoSidedRender") && value > 0) material.both_sides = true;
        }
        const uint32_t used = in.count(4096, 16);
        for (uint32_t n = 0; n < used; ++n) {
            const int32_t picture = in.take<int32_t>();
            in.bytes(4);  // what happens beyond its edges
            const float across = in.number(), down = in.number();
            if (n == 0) material.picture = picture >= 0 && uint32_t(picture) < pictures ? picture : -1, material.scale = {across, down};
        }
        model.materials.push_back(material);
    }
    for (uint32_t i = 0; i < programs; ++i) {  // for a newer graphics card than the console's
        in.bytes(in.take<uint32_t>());
        for (uint32_t blocks = in.count(4096, kName + 12); blocks; --blocks) {
            in.bytes(kName + 8);
            for (uint32_t left = in.count(1 << 16, kName + 8); left; --left) in.bytes(kName + 8);
        }
        for (uint32_t left = in.count(4096, kName + 8); left; --left) in.bytes(kName + 8);
    }
    for (uint32_t i = 0; i < pictures; ++i) {
        const uint32_t size = in.take<uint32_t>();
        model.pictures.push_back(picture_of(in.bytes(size), size));
    }
    return model;
}

// ---- the game's .spr ----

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

// ---- from one to the other ----

std::optional<Matrix> inverse(const Matrix& m) {
    std::array<std::array<double, 8>, 4> rows{};
    for (size_t i = 0; i < 4; ++i)
        for (size_t j = 0; j < 4; ++j) rows[i][j] = m[i * 4 + j], rows[i][4 + j] = i == j;
    for (size_t i = 0; i < 4; ++i) {
        const auto best = std::max_element(rows.begin() + ptrdiff_t(i), rows.end(), [&](const auto& a, const auto& b) { return std::abs(a[i]) < std::abs(b[i]); });
        std::swap(rows[i], *best);
        if (!(std::abs(rows[i][i]) > 1e-9)) return {};
        const double by = rows[i][i];
        for (double& number : rows[i]) number /= by;
        for (size_t other = 0; other < 4; ++other)
            if (const double part = rows[other][i]; other != i)
                for (size_t j = 0; j < 8; ++j) rows[other][j] -= part * rows[i][j];
    }
    Matrix out;
    for (size_t i = 0; i < 16; ++i)
        if (out[i] = float(rows[i / 4][4 + i % 4]); !std::isfinite(out[i])) return {};
    return out;
}

Matrix times(const Matrix& a, const Matrix& b) {
    Matrix out{};
    for (size_t i = 0; i < 4; ++i)
        for (size_t j = 0; j < 4; ++j)
            for (size_t k = 0; k < 4; ++k) out[i * 4 + j] += a[i * 4 + k] * b[k * 4 + j];
    return out;
}

Vec moved(const Vec& v, const Matrix& m, float place) {
    Vec out;
    for (size_t i = 0; i < 3; ++i) out[i] = v[0] * m[i] + v[1] * m[4 + i] + v[2] * m[8 + i] + place * m[12 + i];
    return out;
}

// What moves a vertex: a bone of the game, and how the vertex gets to the place where that bone holds it at rest.
struct Holder {
    uint32_t node = 0;
    Matrix to_game{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
};

// A bone that the game does not have stays still against the next one above it that it has.
std::vector<Holder> holders(const Source& model, const Structure& game) {
    const auto& skeleton = const_cast<Structure&>(game).all("BONE");
    if (skeleton.empty()) throw std::runtime_error("the model that it goes with has no bones");
    const size_t at = skeleton[0][3];
    const uint32_t count = game.get(at + 4), places = game.get(at + 20);
    std::vector<std::optional<Holder>> own;
    for (const auto& bone : model.bones) {
        auto& holder = own.emplace_back();
        const auto back = bone.node < count ? inverse(bone.node_at_rest) : std::nullopt;
        if (!back) continue;
        Matrix rest;
        for (size_t i = 0; i < 16; ++i) rest[i] = game.number(at + places + size_t(bone.node) * 64 + i * 4);
        holder = Holder{bone.node, times(*back, rest)};
    }
    std::vector<Holder> out;
    for (size_t i = 0; i < own.size(); ++i) {
        size_t bone = i, steps = 0;
        while (!own[bone] && model.bones[bone].parent != kNoBone && ++steps < own.size()) bone = model.bones[bone].parent;
        out.push_back(own[bone].value_or(Holder{}));
    }
    return out;
}

struct Vertex {
    Vec place, normal;
    std::array<float, 2> uv;
    std::array<float, 4> weight{};
    std::array<uint32_t, 4> node{};
};
struct Mesh {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> triangles;
};

Vertex vertex_of(const Source& model, uint32_t number, const std::vector<uint16_t>& bones, const std::vector<Holder>& holders, const std::array<float, 2>& scale) {
    const uint8_t* data = model.vertices + size_t(number) * kVertex;
    std::array<float, 8> numbers;  // place, normal, picture
    std::array<int8_t, 4> which;
    std::array<float, 4> weight{};
    std::memcpy(numbers.data(), data, sizeof numbers), std::memcpy(which.data(), data + 44, 4), std::memcpy(weight.data(), data + 48, 12);
    weight[3] = 1 - weight[0] - weight[1] - weight[2];
    for (const auto& list : {std::span<float>(numbers), std::span<float>(weight)})
        for (const float number : list)
            if (!(std::abs(number) < 1e6f)) throw std::runtime_error("a vertex of it has a number that is none");
    Vertex out{{}, {}, {numbers[6] * scale[0], numbers[7] * scale[1]}, {}, {}};
    float all = 0;
    size_t used = 0;
    const auto hold = [&](const Holder& holder, float part) {
        const Vec place = moved({numbers[0], numbers[1], numbers[2]}, holder.to_game, 1), normal = moved({numbers[3], numbers[4], numbers[5]}, holder.to_game, 0);
        for (size_t i = 0; i < 3; ++i) out.place[i] += place[i] * part, out.normal[i] += normal[i] * part;
        size_t slot = 0;
        while (slot < used && out.node[slot] != holder.node) ++slot;
        used = std::max(used, slot + 1);
        out.node[slot] = holder.node, out.weight[slot] += part, all += part;
    };
    for (size_t i = 0; i < 4; ++i)
        if (weight[i] > 1e-4f && which[i] >= 0 && size_t(which[i]) < bones.size()) hold(holders[bones[size_t(which[i])]], weight[i]);
    if (!(all > 0)) hold(bones.empty() ? Holder{} : holders[bones[0]], 1);
    const float length = std::sqrt(out.normal[0] * out.normal[0] + out.normal[1] * out.normal[1] + out.normal[2] * out.normal[2]);
    for (size_t i = 0; i < 3; ++i) out.place[i] /= all, out.normal[i] = length > 1e-8f ? out.normal[i] / length : i == 1;
    for (float& part : out.weight) part /= all;
    return out;
}

// One mesh for each material that is used.
std::map<uint32_t, Mesh> meshes_of(const Source& model, const std::vector<Holder>& holders) {
    std::map<uint32_t, Mesh> meshes;
    size_t triangles = 0;
    for (const auto& part : model.parts) {
        const Material& material = model.materials[part.material];
        if (material.outline) continue;  // the game draws its own outlines
        for (uint32_t i = part.first; i < part.first + part.count; ++i) {
            const auto& from = model.submeshes[i];
            if ((triangles += from.count / 3) > 1'000'000) throw std::runtime_error("it has too many triangles for the game");
            Mesh& mesh = meshes[part.material];
            std::unordered_map<uint32_t, uint32_t> known;
            for (uint32_t n = from.first; n < from.first + from.count / 3 * 3; ++n) {
                const auto [place, added] = known.try_emplace(model.indices[n], uint32_t(mesh.vertices.size()));
                if (added) mesh.vertices.push_back(vertex_of(model, model.indices[n], from.bones, holders, material.scale));
                mesh.triangles.push_back(place->second);
            }
        }
    }
    std::erase_if(meshes, [](const auto& mesh) { return mesh.second.triangles.empty(); });
    if (meshes.empty()) throw std::runtime_error("there is nothing in it that can be shown");

    // The files do not say which side of a triangle is the front: like the original, let the normals decide for the whole model.
    int64_t front = 0;
    for (const auto& [material, mesh] : meshes)
        for (size_t i = 0; i < mesh.triangles.size(); i += 3) {
            const Vertex &a = mesh.vertices[mesh.triangles[i]], &b = mesh.vertices[mesh.triangles[i + 1]], &c = mesh.vertices[mesh.triangles[i + 2]];
            float along = 0;
            for (size_t x = 0; x < 3; ++x) {
                const size_t y = (x + 1) % 3, z = (x + 2) % 3;
                along += ((b.place[y] - a.place[y]) * (c.place[z] - a.place[z]) - (b.place[z] - a.place[z]) * (c.place[y] - a.place[y])) * (a.normal[x] + b.normal[x] + c.normal[x]);
            }
            front += (along > 0) - (along < 0);
        }
    if (front < 0)
        for (auto& [material, mesh] : meshes)
            for (size_t i = 0; i < mesh.triangles.size(); i += 3) std::swap(mesh.triangles[i + 1], mesh.triangles[i + 2]);
    return meshes;
}

// The game draws strips: every vertex makes a triangle with the two before it. Long ones, joined by triangles without a surface.
std::vector<uint32_t> strip_of(const std::vector<uint32_t>& triangles) {
    const size_t count = triangles.size() / 3;
    const auto edge = [](uint32_t a, uint32_t b) { return uint64_t(a) << 32 | b; };
    std::unordered_multimap<uint64_t, uint32_t> by_edge;  // the triangle to the left of an edge
    for (uint32_t t = 0; t < count; ++t)
        for (size_t i = 0; i < 3; ++i) by_edge.emplace(edge(triangles[t * 3 + i], triangles[t * 3 + (i + 1) % 3]), t);
    std::vector<bool> done(count);
    const auto follow = [&](uint32_t first, size_t turn, std::vector<uint32_t>& used) {
        std::vector<uint32_t> strip;
        for (size_t i = 0; i < 3; ++i) strip.push_back(triangles[first * 3 + (turn + i) % 3]);
        done[first] = true, used = {first};
        for (bool found = true; found;) {
            found = false;
            uint32_t a = strip[strip.size() - 2], b = strip.back();
            if (strip.size() % 2) std::swap(a, b);  // every second triangle of a strip is turned round
            const auto [from, to] = by_edge.equal_range(edge(a, b));
            for (auto next = from; next != to && !found; ++next) {
                if (done[next->second]) continue;
                const uint32_t* const corner = &triangles[next->second * 3];
                size_t i = 0;
                while (corner[i] != a || corner[(i + 1) % 3] != b) ++i;
                strip.push_back(corner[(i + 2) % 3]);
                done[next->second] = found = true;
                used.push_back(next->second);
            }
        }
        return strip;
    };
    std::vector<uint32_t> out;
    for (uint32_t t = 0; t < count; ++t) {
        if (done[t]) continue;
        std::vector<uint32_t> best;
        size_t turn = 0;
        std::vector<uint32_t> used;
        for (size_t i = 0; i < 3; ++i) {
            const std::vector<uint32_t> strip = follow(t, i, used);
            for (const uint32_t one : used) done[one] = false;
            if (strip.size() > best.size()) best = strip, turn = i;
        }
        best = follow(t, turn, used);
        if (!out.empty()) {
            out.push_back(out.back()), out.push_back(best[0]);
            if (out.size() % 2) out.push_back(best[0]);
        }
        out.insert(out.end(), best.begin(), best.end());
    }
    return out;
}

uint32_t bits(float number) { return std::bit_cast<uint32_t>(number); }

// A picture in the form that the game's own models have, before its pixels are put in the order of the Xbox 360.
struct Pictures {
    Structure list;
    Bytes pixels;
    std::vector<std::string> names;

    Pictures() {
        std::memcpy(&list.head[0], "PRPS", 4);
        if constexpr (std::endian::native == std::endian::big) list.head[0] = Structure::tag("SPRP");
        list.types.push_back({{Structure::tag("TX2D"), 0x10002, 0}, {}});
    }
    void add(const std::string& name, uint32_t width, uint32_t height, uint32_t format, const std::vector<std::span<const uint8_t>>& sizes) {
        const uint32_t start = uint32_t(pixels.size());
        for (const auto& size : sizes) pixels.insert(pixels.end(), size.begin(), size.end());
        const uint32_t at = list.add({format == 24 ? 0x22u : 2u, start, 0, uint32_t(pixels.size()) - start, width << 16 | height, 0x10000 | uint32_t(sizes.size()), 0, 0xa7280a80, format << 24});
        list.types[0].entries.push_back({Structure::tag("TX2D"), 0, list.name(name), at, 36, 0, 0, 0});
        names.push_back(name);
    }
};

// Leaves the largest sizes of the largest pictures out until all fit.
void make_fit(std::vector<Picture>& pictures) {
    const auto size = [](const Picture& picture) {
        size_t sum = 0;
        for (const auto& one : picture.sizes) sum += one.size();
        return sum;
    };
    for (;;) {
        size_t all = 0;
        Picture* largest = nullptr;
        for (Picture& picture : pictures) {
            all += size(picture);
            if (picture.sizes.size() > 1 && std::min(picture.width, picture.height) > 64 && (!largest || size(picture) > size(*largest))) largest = &picture;
        }
        if (all <= kMostPixels) return;
        if (!largest) throw std::runtime_error("its pictures are too large for the game");
        largest->sizes.erase(largest->sizes.begin()), largest->width /= 2, largest->height /= 2;
    }
}

// The game's model with nothing to see, but all its names: the eyes, the mouth and the clothes that move are looked up by them.
void empty(Structure& game, Bytes& vertices) {
    size_t most = 0;
    std::set<uint32_t> done;
    for (const auto& entry : game.all("VBUF")) {
        const size_t at = entry[3];
        const uint32_t count = game.get(at + 16), kinds = game.get(at + 24) & 0xffff, list = game.get(at + 28);
        uint32_t start = 0, own = 0, step = 0;
        for (uint32_t i = 0; i < kinds && done.insert(list + i * 20).second; ++i) {
            const size_t kind = size_t(list) + i * 20;
            const uint32_t place = game.get(kind + 16);
            if (step && place >= start + uint64_t(step) * count) own += (step * 3 + 15) & ~15u, start = place;
            step = game.get(kind + 12) & 0xffff;
            game.set(kind + 16, own + (place - start));
            most = std::max<size_t>(most, size_t(own) + step * 3);
            if (most > kMostVertexBytes) throw std::runtime_error("the model that it goes with cannot be read");
        }
        game.set(at + 8, 0), game.set(at + 16, 3);
    }
    vertices.assign((most + 31) & ~size_t(31), 0);
    for (const auto& entry : game.all("VBUF")) game.set(entry[3] + 12, uint32_t(vertices.size()));
}

// The material of the game's model that colours least: only a picture and the ramps that make light and shadow look drawn.
struct Look {
    std::vector<uint32_t> numbers;  // of the material, the pictures begin at word 28
    std::vector<uint32_t> rows;     // what belongs to it
    std::set<std::string> ramps;    // names of pictures
};
Look plain_look(Structure& game) {
    std::optional<Look> best;
    float least = 0;
    for (const auto& entry : game.all("MTRL")) {
        if (entry[4] < 192) continue;
        Look look{game.words(entry[3], 192), game.words(entry[6], entry[5] > 16 ? 0 : entry[5] * 20), {}};
        std::vector<uint32_t> ramps;
        float tint = 0;
        for (size_t slot = 28; slot < 48; slot += 2) {
            const std::string use = look.numbers[slot] ? game.text(look.numbers[slot]) : "";
            if (use == "TOONMAP" || use == "INCANDESCENCEMAP_RAMP") ramps.push_back(look.numbers[slot]), ramps.push_back(look.numbers[slot + 1]), look.ramps.insert(game.text(look.numbers[slot + 1]));
            else if (!use.empty() && use != "COLORMAP") tint += 10;  // it is made for more pictures
        }
        if (ramps.empty() || game.text(ramps[0]) == "INCANDESCENCEMAP_RAMP") tint += 100;
        for (const size_t colour : {4, 12}) {
            const auto [low, high] = std::minmax({std::bit_cast<float>(look.numbers[colour]), std::bit_cast<float>(look.numbers[colour + 1]), std::bit_cast<float>(look.numbers[colour + 2])});
            tint += high - low;
        }
        if (best && !(tint < least)) continue;
        std::fill(look.numbers.begin() + 28, look.numbers.end(), 0);
        std::ranges::copy(ramps, look.numbers.begin() + 30);
        best = std::move(look), least = tint;
    }
    if (!best) throw std::runtime_error("the model that it goes with has no material");
    return *best;
}

}  // namespace

std::vector<std::string> convert_xv2_model(const Bytes& file, Bytes& structure, Bytes& vertices, Bytes& pixels) {
    Source model = read(file);
    Structure game(structure);
    const std::map<uint32_t, Mesh> meshes = meshes_of(model, holders(model, game));
    Look look = plain_look(game);
    if (game.all("SHAP").empty()) throw std::runtime_error("the model that it goes with has no shape");
    const Structure::Entry shape = game.all("SHAP").back();
    std::vector<uint32_t> shape_rows = game.words(shape[6], shape[5] > 16 ? 0 : shape[5] * 20);
    empty(game, vertices);

    // Pictures: the used ones, and the game's own ones that are small.
    std::set<int32_t> wanted;
    size_t grey = 0, palettes = 0;
    for (const auto& [number, mesh] : meshes) {
        const Material& material = model.materials[number];
        palettes += material.palette;
        if (material.picture >= 0 && model.pictures[size_t(material.picture)].format) wanted.insert(material.picture);
        else ++grey;
    }
    for (size_t i = 0; i < model.pictures.size(); ++i)
        if (!wanted.contains(int32_t(i))) model.pictures[i] = {};
    make_fit(model.pictures);
    Pictures pictures;
    // One light grey block, for what has no picture.
    static const std::array<uint8_t, 8 * 16> kGrey = [] {
        std::array<uint8_t, 8 * 16> blocks{};
        for (size_t i = 0; i < blocks.size(); i += 8) blocks[i] = blocks[i + 2] = 0x18, blocks[i + 1] = blocks[i + 3] = 0xc6;
        return blocks;
    }();
    const auto picture_name = [&](int32_t number) { return number >= 0 && model.pictures[size_t(number)].format ? "xv2_picture_" + std::to_string(number) : std::string("xv2_grey"); };
    if (grey) pictures.add("xv2_grey", 16, 16, 8, {std::span<const uint8_t>(kGrey)});
    for (const int32_t number : wanted) {
        const Picture& picture = model.pictures[size_t(number)];
        pictures.add(picture_name(number), picture.width, picture.height, picture.format, picture.sizes);
    }
    Bytes list = pictures.list.write(), added = std::move(pictures.pixels), kept;
    convert_ps3_textures(list, added, TextureUse::Character);

    auto& all_pictures = game.all("TX2D");
    std::optional<std::vector<uint32_t>> small;  // stands in for the large ones, which nothing shows any more
    for (int pass = 0; pass < 2; ++pass)
        for (const auto& entry : all_pictures) {
            const size_t at = entry[3];
            const uint8_t format = uint8_t(game.get(at + 32) >> 24);
            const bool keep = format == 0 || look.ramps.contains(game.text(entry[2]));
            if (pass == 0 && keep) {
                const uint32_t from = game.get(at + 4), size = game.get(at + 12);
                if (from > pixels.size() || size > pixels.size() - from) throw std::runtime_error("the model that it goes with has a picture that is not there");
                kept.resize((kept.size() + 0xfff) & ~size_t(0xfff));
                game.set(at + 4, uint32_t(kept.size()));
                kept.insert(kept.end(), pixels.begin() + from, pixels.begin() + from + size);
                if (!small) small = game.words(entry[3], 36);
            } else if (pass == 1 && !keep && small) {
                for (size_t i = 0; i < small->size(); ++i) game.set(at + i * 4, (*small)[i]);
            }
        }
    if (!small) throw std::runtime_error("the model that it goes with has no ramp for the light");
    kept.resize((kept.size() + 0xfff) & ~size_t(0xfff));
    for (const Texture& picture : read_textures(list)) {
        std::vector<uint32_t> words;
        for (size_t i = 0; i < 36; i += 4) words.push_back(read_u32(list, picture.descriptor + i));
        words[1] += uint32_t(kept.size());
        const uint32_t at = game.add(words);
        all_pictures.push_back({Structure::tag("TX2D"), 0, game.name(picture.name), at, 36, 0, 0, 0});
    }
    kept.insert(kept.end(), added.begin(), added.end());
    pixels = std::move(kept);

    // The scene: where the game finds what to draw.
    const auto& scenes = game.all("SCNE");
    size_t nodes = 0;
    for (uint32_t i = 0; !scenes.empty() && i < std::min(scenes[0][5], 64u); ++i)
        if (game.text(game.get(scenes[0][6] + i * 20)) == "[NODES]") nodes = scenes[0][6] + i * 20;
    if (!nodes || !game.get(nodes + 12)) throw std::runtime_error("the model that it goes with has no scene");
    std::vector<uint32_t> old_rows = game.words(game.get(nodes + 16), game.get(nodes + 12) * 20), rows;
    if (old_rows.size() < 5) throw std::runtime_error("the model that it goes with has no scene");
    const uint32_t root = old_rows[old_rows.size() - 5];

    for (const auto& [number, mesh] : meshes)
    for (size_t first = 0; first < mesh.triangles.size(); first += kMostTogether) {
        const Material& material = model.materials[number];
        const std::string material_own = "xv2_" + std::to_string(number), own = material_own + (first ? "_" + std::to_string(first / kMostTogether) : "");
        // A name that ends so is drawn from both sides: see docs/MODS.md.
        const uint32_t material_name = game.name(material_own + (material.both_sides ? "_twosided" : "")), shape_name = game.name(own + "Shape"), mesh_name = game.name(own + "Shape:" + own);

        if (!first) {
            look.numbers[28] = game.name("COLORMAP"), look.numbers[29] = game.name(picture_name(material.picture));
            const uint32_t numbers_at = game.add(look.numbers), rows_at = game.add(look.rows);
            game.all("MTRL").push_back({Structure::tag("MTRL"), 0, material_name, numbers_at, 192, uint32_t(look.rows.size() / 5), rows_at, 0});
        }

        const std::vector<uint32_t> strip = strip_of({mesh.triangles.begin() + ptrdiff_t(first), mesh.triangles.begin() + ptrdiff_t(std::min(first + kMostTogether, mesh.triangles.size()))});
        uint32_t held = 1;
        Vec low = mesh.vertices[0].place, high = low;
        for (const Vertex& vertex : mesh.vertices) {
            for (uint32_t i = 0; i < 4; ++i)
                if (vertex.weight[i] > 0) held = std::max(held, i + 1);
            for (size_t i = 0; i < 3; ++i) low[i] = std::min(low[i], vertex.place[i]), high[i] = std::max(high[i], vertex.place[i]);
        }
        const uint32_t start = uint32_t(vertices.size()), count = uint32_t(strip.size()), size = count * 72;
        if (vertices.size() + size_t(count) * 72 > kMostVertexBytes) throw std::runtime_error("it has too many triangles for the game");
        vertices.resize(vertices.size() + ((size + 31) & ~31u));
        for (uint32_t i = 0; i < count; ++i) {
            const Vertex& vertex = mesh.vertices[strip[i]];
            size_t at = start + size_t(i) * 32;
            for (const float value : {vertex.place[0], vertex.place[1], vertex.place[2], 1.f, vertex.normal[0], vertex.normal[1], vertex.normal[2], 0.f}) write_u32(vertices, at, bits(value)), at += 4;
            at = start + size_t(count) * 32 + size_t(i) * 32;
            for (size_t n = 0; n < 4; ++n) write_u32(vertices, at + n * 4, bits(vertex.weight[n])), write_u32(vertices, at + 16 + n * 4, vertex.node[n]);
            at = start + size_t(count) * 64 + size_t(i) * 8;
            write_u32(vertices, at, bits(vertex.uv[0])), write_u32(vertices, at + 4, bits(vertex.uv[1]));
        }
        std::vector<uint32_t> kinds;
        const uint32_t map = game.name("map1");
        const auto kind = [&](uint32_t name, uint32_t use, uint32_t index, uint32_t format, uint32_t step, uint32_t place) {
            for (const uint32_t word : {0u, name, use << 16 | index, format << 16 | step, place}) kinds.push_back(word);
        };
        kind(0, 0, 0, 11, 32, 0), kind(0, 2, 0, 11, 32, 16);                                             // place, normal
        for (uint32_t i = 0; i < held; ++i) kind(0, 6, i, 8, 32, count * 32 + i * 4);                    // weights
        for (uint32_t i = 0; i < held; ++i) kind(0, 7, i, 2, 32, count * 32 + 16 + i * 4);               // bones
        kind(map, 5, 0, 9, 8, count * 64);                                                               // place in the picture
        const uint32_t kinds_at = game.add(kinds), all_kinds = uint32_t(kinds.size() / 5);
        const uint32_t mesh_at = game.add({4, 0, start, size, count, 0x60000, all_kinds << 16 | all_kinds, kinds_at});
        game.all("VBUF").push_back({Structure::tag("VBUF"), 0, mesh_name, mesh_at, 32, 0, 0, 0});

        const uint32_t shape_at = game.add({bits((low[0] + high[0]) / 2), bits((low[1] + high[1]) / 2), bits((low[2] + high[2]) / 2), bits(1), bits(low[0]), bits(low[1]), bits(low[2]), bits(1),
                                            bits(high[0]), bits(high[1]), bits(high[2]), bits(1)});
        const uint32_t shape_rows_at = game.add(shape_rows);
        game.all("SHAP").push_back({Structure::tag("SHAP"), 0, shape_name, shape_at, 48, uint32_t(shape_rows.size() / 5), shape_rows_at, 0});

        std::vector<uint32_t> uses{material_name, 0, 0};
        for (size_t slot = 28; slot < 48 && look.numbers[slot]; slot += 2) uses.insert(uses.end(), {look.numbers[slot], map, 0}), ++uses[2];
        const uint32_t uses_at = game.add(uses), use_row = game.add({game.name("[MATERIAL]"), uses_at, uint32_t(uses.size() * 4), 0, 0});
        const uint32_t node_name = game.name("|model|" + own), node_mesh = game.name("|model|" + own + ":" + own);
        const uint32_t mesh_node = game.add({1, game.name("mesh"), mesh_name, 0, node_name}), shape_node = game.add({1, game.name("shape"), shape_name, 0, root});
        rows.insert(rows.end(), {node_mesh, mesh_node, 20, 1, use_row, node_name, shape_node, 20, 0, 0});
    }
    rows.insert(rows.end(), old_rows.begin(), old_rows.end());
    const uint32_t rows_at = game.add(rows);
    game.set(nodes + 12, uint32_t(rows.size() / 5)), game.set(nodes + 16, rows_at);
    game.head[10] = uint32_t(vertices.size()), game.head[12] = uint32_t(pixels.size());
    structure = game.write();

    std::vector<std::string> lost;
    if (grey) lost.push_back(std::to_string(grey) + " of its " + std::to_string(meshes.size()) + " materials have no picture that this port can show, they are grey");
    if (palettes) lost.push_back(std::to_string(palettes) + " of its " + std::to_string(meshes.size()) + " materials take colours from a palette, which only the file's own shaders can do");
    return lost;
}

}  // namespace rb2::modloader
