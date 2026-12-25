#include "other_model.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <stdexcept>
#include <unordered_map>

#include "block_pictures.h"
#include "game_structure.h"

namespace rb2::modloader {

namespace {

// The console draws at most 65535 corners at once, and a triangle needs up to 6 in a strip.
constexpr size_t kMostTogether = 65535 / 6 * 3;

// What moves a vertex: a bone of the game, and how the vertex gets to the place where that bone holds it at rest.
struct Holder {
    uint32_t node = 0;
    Matrix to_game{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
};

// A bone that the game does not have stays still against the next one above it that it has.
std::vector<Holder> holders(const Source& model, const std::vector<Matrix>& rest) {
    std::vector<std::optional<Holder>> own;
    for (const auto& bone : model.bones) {
        auto& holder = own.emplace_back();
        if (bone.node < rest.size() && bone.to_node) holder = Holder{bone.node, times(*bone.to_node, rest[bone.node])};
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

Vertex vertex_of(const Corner& corner, const std::vector<Holder>& holders, const std::array<float, 2>& scale) {
    for (const auto& list : {std::span<const float>(corner.place), std::span<const float>(corner.normal), std::span<const float>(corner.uv), std::span<const float>(corner.weight)})
        for (const float number : list)
            if (!(std::abs(number) < 1e6f)) throw std::runtime_error("a vertex of it has a number that is none");
    Vertex out{{}, {}, {corner.uv[0] * scale[0], corner.uv[1] * scale[1]}, {}, {}};
    struct Hold {
        float part = 0;
        const Holder* holder = nullptr;
    };
    std::array<Hold, 8> holds;
    for (size_t i = 0; i < holds.size(); ++i)
        if (corner.weight[i] > 1e-4f && corner.bone[i] < holders.size()) holds[i] = {corner.weight[i], &holders[corner.bone[i]]};
    float all = 0;
    size_t used = 0;
    const auto hold = [&](const Holder& holder, float part) {
        size_t slot = 0;
        while (slot < used && out.node[slot] != holder.node) ++slot;
        if (slot == out.node.size()) return;  // the game has four for a vertex
        const Vec place = moved(corner.place, holder.to_game, 1), normal = moved(corner.normal, holder.to_game, 0);
        for (size_t i = 0; i < 3; ++i) out.place[i] += place[i] * part, out.normal[i] += normal[i] * part;
        used = std::max(used, slot + 1);
        out.node[slot] = holder.node, out.weight[slot] += part, all += part;
    };
    if (std::ranges::count_if(holds, [](const Hold& h) { return h.holder; }) > 4) std::ranges::stable_sort(holds, std::greater(), &Hold::part);
    for (const Hold& one : holds)
        if (one.holder) hold(*one.holder, one.part);
    if (!(all > 0)) hold(corner.bone[0] < holders.size() ? holders[corner.bone[0]] : Holder{}, 1);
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
                if (added) mesh.vertices.push_back(vertex_of(from.corner(model.indices[n]), holders, material.scale));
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
            tint += colour == 4 ? 1 - low : high - low;  // the first is what shadow leaves of the picture: nothing on black hair
        }
        if (best && !(tint < least)) continue;
        std::fill(look.numbers.begin() + 28, look.numbers.end(), 0);
        std::ranges::copy(ramps, look.numbers.begin() + 30);
        best = std::move(look), least = tint;
    }
    if (!best) throw std::runtime_error("the model that it goes with has no material");
    return *best;
}

// The whole model in place of the game's.
std::vector<std::string> replace_model(Source model, Structure& game, Bytes& vertices, Bytes& pixels) {
    const std::map<uint32_t, Mesh> meshes = meshes_of(model, holders(model, rest_of(game)));
    Look look = plain_look(game);
    Scene scene(game);
    empty(game, vertices);

    // Pictures: the used ones, and the game's own ones that are small.
    std::set<int32_t> wanted;
    size_t grey = 0;
    for (const auto& [number, mesh] : meshes) {
        const Material& material = model.materials[number];
        if (material.picture >= 0 && model.pictures[size_t(material.picture)].kind) wanted.insert(material.picture);
        else ++grey;
    }
    std::list<Bytes> made;
    for (size_t i = 0; i < model.pictures.size(); ++i)
        if (wanted.contains(int32_t(i))) make_dxt(model.pictures[i], made);
        else model.pictures[i] = {};
    make_fit(model.pictures, kMostPixels);
    Pictures pictures;
    // One light grey block, for what has no picture.
    static const std::array<uint8_t, 8 * 16> kGrey = [] {
        std::array<uint8_t, 8 * 16> blocks{};
        for (size_t i = 0; i < blocks.size(); i += 8) blocks[i] = blocks[i + 2] = 0x18, blocks[i + 1] = blocks[i + 3] = 0xc6;
        return blocks;
    }();
    const auto picture_name = [&](int32_t number) { return number >= 0 && model.pictures[size_t(number)].kind ? "xv2_picture_" + std::to_string(number) : std::string("xv2_grey"); };
    if (grey) pictures.add("xv2_grey", 16, 16, 8, false, {std::span<const uint8_t>(kGrey)});
    for (const int32_t number : wanted) {
        const Picture& picture = model.pictures[size_t(number)];
        pictures.add(picture_name(number), picture.width, picture.height, picture.kind == Picture::kDxt5 ? 24 : 8, picture.kind == Picture::kDxt5 && picture.alpha != Picture::kIgnored, picture.sizes);
    }
    keep_pictures(game, pixels, [&](const std::string& name, uint32_t format) { return format == 0 || look.ramps.contains(name); });
    add_pictures(game, pixels, pictures);

    for (const auto& [number, mesh] : meshes)
    for (size_t first = 0; first < mesh.triangles.size(); first += kMostTogether) {
        const Material& material = model.materials[number];
        const std::string material_own = "xv2_" + std::to_string(number), own = material_own + (first ? "_" + std::to_string(first / kMostTogether) : "");
        // A name that ends so is drawn from both sides: see docs/MODS.md.
        const uint32_t material_name = game.name(material_own + (material.both_sides ? "_twosided" : ""));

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
        std::vector<uint32_t> uses{material_name, 0, 0};
        for (size_t slot = 28; slot < 48 && look.numbers[slot]; slot += 2) uses.insert(uses.end(), {look.numbers[slot], map, 0}), ++uses[2];
        scene.add(own, {4, 0, start, size, count, 0x60000, all_kinds << 16 | all_kinds, kinds_at}, low, high, uses);
    }
    scene.write(true);

    std::vector<std::string> lost;
    if (grey) lost.push_back(std::to_string(grey) + " of its " + std::to_string(meshes.size()) + " materials have no picture that this port can show, they are grey");
    lost.insert(lost.end(), model.lost.begin(), model.lost.end());
    return lost;
}

}  // namespace

std::vector<std::string> convert_model(std::string_view kind, const Bytes& file, Bytes& structure, Bytes& vertices, Bytes& pixels) {
    Structure game(structure);
    std::vector<std::string> lost;
    if (kind == ".xv2char") lost = replace_model(read_xv2_model(file), game, vertices, pixels);
    else if (kind == ".szchar") lost = replace_model(read_sz_model(file, rest_of(game)), game, vertices, pixels);
    else if (kind == ".szshade") lost = add_sz_look(file, game, pixels);
    else lost = add_fur(file, game, vertices, pixels);
    game.head[10] = uint32_t(vertices.size()), game.head[12] = uint32_t(pixels.size());
    structure = game.write();
    return lost;
}

}  // namespace rb2::modloader
