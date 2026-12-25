// Files that leave the game's own model as it is and only give it another look: .szshade has pictures for some of its meshes, .utfur has fur.
#include <algorithm>
#include <bit>
#include <cmath>
#include <map>
#include <set>
#include <stdexcept>

#include "block_pictures.h"
#include "game_structure.h"
#include "little_reader.h"
#include "sz_file.h"

namespace rb2::modloader {
namespace {

// What the game knows about the vertices of one of its meshes.
struct Mesh {
    std::string name;
    std::vector<uint32_t> words;
    struct Kind {
        uint32_t use, format, step, place;  // `place` from the start of the file with the vertices
    };
    std::vector<Kind> kinds;
    uint32_t start() const { return words[2]; }
    uint32_t size() const { return words[3]; }
    uint32_t count() const { return words[4]; }
    const Kind* find(uint32_t use) const {
        const auto kind = std::ranges::find(kinds, use, &Kind::use);
        return kind == kinds.end() ? nullptr : &*kind;
    }
};
constexpr uint32_t kPlace = 0, kNormal = 2 << 16, kUv = 5 << 16, kFourFloats = 11, kTwoFloats = 9;

std::vector<Mesh> meshes_of(Structure& game) {
    std::vector<Mesh> out;
    for (const auto& entry : game.all("VBUF")) {
        Mesh& mesh = out.emplace_back(Mesh{game.text(entry[2]), game.words(entry[3], 32), {}});
        for (uint32_t i = 0; i < (mesh.words[6] & 0xffff); ++i) {
            const auto row = game.words(mesh.words[7] + i * 20, 20);
            mesh.kinds.push_back({row[2], row[3] >> 16, row[3] & 0xffff, mesh.start() + row[4]});
        }
    }
    return out;
}

const Structure::Entry& material_of(Structure& game, const std::string& name) {
    const auto& all = game.all("MTRL");
    const auto entry = std::ranges::find_if(all, [&](const Structure::Entry& e) { return game.text(e[2]) == name; });
    if (entry == all.end() || (*entry)[4] < 192) throw std::runtime_error("the model that it goes with has a mesh without a material");
    return *entry;
}

// The pictures of a material: what for, and which.
std::vector<std::pair<std::string, std::string>> pictures_of(const Structure& game, const Structure::Entry& material) {
    std::vector<std::pair<std::string, std::string>> out;
    for (uint32_t at = material[3] + 112; at < material[3] + 192; at += 8)
        if (game.get(at)) out.emplace_back(game.text(game.get(at)), game.text(game.get(at + 4)));
    return out;
}

// Gives a material only one picture for the colours, and what makes its light look drawn; the game's layers and bumps are for its own pictures.
// Returns what a mesh with it uses; `before` is what it used.
std::vector<uint32_t> set_picture(Structure& game, const Structure::Entry& material, const std::string& picture, const std::vector<uint32_t>& before) {
    std::vector<std::pair<std::string, std::string>> now{{"COLORMAP", picture}};
    for (const auto& one : pictures_of(game, material))
        if (one.first == "TOONMAP" || one.first == "INCANDESCENCEMAP_RAMP") now.push_back(one);
    std::vector<uint32_t> uses{material[2], 0, uint32_t(now.size())};
    for (uint32_t i = 0; i < 10; ++i) {
        const uint32_t use = i < now.size() ? game.name(now[i].first) : 0;
        game.set(material[3] + 112 + i * 8, use), game.set(material[3] + 116 + i * 8, use ? game.name(now[i].second) : 0);
        if (use) uses.insert(uses.end(), {use, before[4], 0});
    }
    return uses;
}

Structure::Entry copy_material(Structure& game, const Structure::Entry& from, const std::string& name) {
    Structure::Entry copy = from;
    copy[2] = game.name(name), copy[3] = game.add(game.words(from[3], from[4])), copy[6] = game.add(game.words(from[6], from[5] * 20));
    game.all("MTRL").push_back(copy);
    return copy;
}

size_t room_for(const Bytes& pixels) { return std::max<size_t>(kMostPixels - std::min(pixels.size(), kMostPixels), 2 << 20); }

}  // namespace

std::vector<std::string> add_sz_look(const Bytes& file, Structure& game, Bytes& pixels) {
    const SzFile sz = read_sz_file(file);
    if (sz.shades.empty()) throw std::runtime_error("it does not say which meshes it is for");
    const std::vector<Mesh> meshes = meshes_of(game);
    Scene scene(game);

    // Each of the game's meshes with the draw for it; with several the one that covers what is behind it.
    std::map<const Mesh*, size_t> draws;
    size_t missing = 0, bare = 0;
    for (size_t i = 0; i < sz.draws.size(); ++i) {
        const auto& shade = sz.shades[i];
        const auto mesh = std::ranges::find_if(meshes, [&](const Mesh& m) { return m.count() == shade.vertices && std::ranges::any_of(m.kinds, [&](const Mesh::Kind& k) { return k.use >> 16 == 5 && k.place == shade.uv; }); });
        if (mesh == meshes.end()) ++missing;
        else if (sz.draws[i].picture < 0 || !sz.pictures[size_t(sz.draws[i].picture)].kind) ++bare;
        else if (const auto [known, added] = draws.try_emplace(&*mesh, i); !added && sz.draws[i].blend == SzFile::Draw::kSolid && sz.draws[known->second].blend != SzFile::Draw::kSolid) known->second = i;
    }
    if (draws.empty()) throw std::runtime_error(missing ? "it is for another model than the one that it goes with" : "it has no colours that can be used without its shaders");

    // The game has the materials of the eyes and the mouth by their names, so a material only becomes two if its meshes no longer look the same.
    std::map<std::string, std::set<int32_t>> looks;
    for (const Mesh& mesh : meshes)
        if (const auto uses = scene.uses_of(mesh.name); !uses.empty()) looks[game.text(uses[0])].insert(draws.contains(&mesh) ? sz.draws[draws[&mesh]].picture : -1);
    std::vector<Picture> pictures;
    std::vector<std::string> names;
    std::set<std::string> replaced;
    std::map<std::pair<std::string, int32_t>, Structure::Entry> materials;
    for (const auto& [mesh, i] : draws) {
        const int32_t number = sz.draws[i].picture;
        const auto uses = scene.uses_of(mesh->name);
        if (uses.empty()) continue;  // the game does not draw it
        const std::string old = game.text(uses[0]), name = "sz_picture_" + std::to_string(number);
        if (std::ranges::find(names, name) == names.end()) {
            names.push_back(name), pictures.push_back(sz.pictures[size_t(number)]);
            pictures.back().alpha = sz.draws[i].blend == SzFile::Draw::kSolid ? Picture::kIgnored : Picture::kSeeThrough;
        }
        auto own = materials.find({old, number});
        if (own == materials.end()) {
            Structure::Entry material = material_of(game, old);
            for (const auto& [use, picture] : pictures_of(game, material)) replaced.insert(picture);
            if (looks[old].size() > 1) material = copy_material(game, material, "sz" + std::to_string(number) + "_" + old);  // the ending has a meaning: see docs/MODS.md
            own = materials.emplace(std::pair(old, number), material).first;
        }
        scene.set_uses(mesh->name, set_picture(game, own->second, name, uses));
    }
    // A picture that nothing shows any more makes room.
    std::set<std::string> shown;
    for (const Structure::Entry& material : game.all("MTRL"))
        if (material[4] >= 192)
            for (const auto& [use, picture] : pictures_of(game, material)) shown.insert(picture);
    keep_pictures(game, pixels, [&](const std::string& name, uint32_t) { return !replaced.contains(name) || shown.contains(name); });
    std::list<Bytes> made;
    for (Picture& picture : pictures) make_dxt(picture, made);
    make_fit(pictures, room_for(pixels));
    Pictures list;
    for (size_t i = 0; i < pictures.size(); ++i) {
        const Picture& p = pictures[i];
        list.add(names[i], p.width, p.height, p.kind == Picture::kDxt5 ? 24 : 8, p.kind == Picture::kDxt5 && p.alpha != Picture::kIgnored, p.sizes);
    }
    add_pictures(game, pixels, list);

    std::vector<std::string> lost{"its shaders are for a newer graphics card, so it has only its colours and the game's own light"};
    if (missing) lost.push_back(std::to_string(missing) + " of its " + std::to_string(sz.draws.size()) + " draws are for a mesh that is not there");
    if (bare) lost.push_back(std::to_string(bare) + " of its " + std::to_string(sz.draws.size()) + " draws have no colours that can be used without its shaders");
    return lost;
}

namespace {

// A picture with its smaller sizes.
struct Sheet {
    uint32_t width = 0, height = 0;
    std::vector<Bytes> sizes;
    // At a place, 0 to 1 and round again; `level` is one of the sizes.
    std::array<float, 4> at(float u, float v, size_t level) const {
        const uint32_t w = std::max(width >> level, 1u), h = std::max(height >> level, 1u);
        const float x = (u - std::floor(u)) * float(w) + float(w) - .5f, y = (v - std::floor(v)) * float(h) + float(h) - .5f;
        const auto left = uint32_t(x), top = uint32_t(y);
        std::array<float, 4> out{};
        for (uint32_t i = 0; i < 4; ++i) {
            const float part = (i % 2 ? x - float(left) : 1 - x + float(left)) * (i / 2 ? y - float(top) : 1 - y + float(top));
            const uint8_t* pixel = &sizes[level][(size_t((top + i / 2) % h) * w + (left + i % 2) % w) * 4];
            for (size_t c = 0; c < 4; ++c) out[c] += pixel[c] * part / 255;
        }
        return out;
    }
    // The size of which `pixels` lie side by side in one of the picture that is made from it.
    size_t level(float pixels) const { return std::min(size_t(std::max(std::log2(std::max(pixels, 1.f)), 0.f)), sizes.size() - 1); }
};

struct Fur {
    uint32_t shells = 0;
    float gap = 0, scale = 1, light = 0, cut_from = 0, cut_to = 0, root = 1, tip = 1;
    std::vector<std::array<uint32_t, 2>> meshes;  // the places of uv and place in the file with the vertices
    Sheet colour, strand;
};

Fur read_fur(const Bytes& file) {
    LittleReader in(file);
    if (in.text(4) != "UTFR") throw std::runtime_error("it is not an .utfur");
    if (const uint32_t version = in.take<uint32_t>(); version != 1) throw std::runtime_error("it has version " + std::to_string(version) + ", not 1");
    Fur fur;
    fur.shells = in.take<uint32_t>();
    if (!fur.shells || fur.shells > 64) throw std::runtime_error("it has no fur");
    for (float* number : {&fur.gap, &fur.scale, &fur.light, &fur.cut_from, &fur.cut_to, &fur.root, &fur.tip}) *number = in.number();
    if (!(std::abs(fur.gap) < 1 && fur.scale > 0 && fur.scale < 1000)) throw std::runtime_error("its fur has no size");
    for (uint32_t left = in.count(4096, 10); left; --left) {
        in.text(in.take<uint16_t>());
        const uint32_t uv = in.take<uint32_t>(), place = in.take<uint32_t>();
        fur.meshes.push_back({uv, place});
    }
    for (uint32_t left = in.count(64, 6); left; --left) {
        const std::string name = in.text(in.take<uint16_t>());
        Sheet sheet;
        const uint32_t sizes = in.count(16, 8);
        for (uint32_t i = 0; i < sizes; ++i) {
            const uint32_t width = in.take<uint32_t>(), height = in.take<uint32_t>();
            if (!width || !height || width > 8192 || height > 8192) throw std::runtime_error("it has a picture without a size");
            const size_t size = size_t(width) * height * 4;
            const uint8_t* const pixels = in.bytes(size);
            if (i == 0) sheet.width = width, sheet.height = height;
            if (sheet.sizes.size() == i && width == std::max(sheet.width >> i, 1u) && height == std::max(sheet.height >> i, 1u)) sheet.sizes.emplace_back(pixels, pixels + size);
        }
        if (name == "color") fur.colour = std::move(sheet);
        else if (name == "strand") fur.strand = std::move(sheet);
    }
    if (fur.colour.sizes.empty() || fur.strand.sizes.empty()) throw std::runtime_error("it has no pictures of the fur");
    return fur;
}

}  // namespace

// The original draws the mesh again for every shell, each one further out, with a shader that lets more and more of it be seen through. Here each shell is
// a mesh of the model with a picture of its own, in which that is already worked out.
// shortcut: 6 shells of a hundred thousand vertices each fit beside the largest models; more need vertices that the shells share.
std::vector<std::string> add_fur(const Bytes& file, Structure& game, Bytes& vertices, Bytes& pixels) {
    constexpr uint32_t kMostShells = 6;
    const Fur fur = read_fur(file);
    std::vector<Mesh> meshes;
    size_t bytes = 0;
    for (Mesh& mesh : meshes_of(game)) {
        const Mesh::Kind *place = mesh.find(kPlace), *normal = mesh.find(kNormal);
        if (!place || std::ranges::none_of(fur.meshes, [&](const auto& m) { return m[1] == place->place; })) continue;
        const Mesh::Kind* uv = mesh.find(kUv);
        for (const auto& [use, format, own] : {std::tuple(place, kFourFloats, 16u), std::tuple(normal, kFourFloats, 16u), std::tuple(uv, kTwoFloats, 8u)})
            if (!use || use->format != format || !mesh.count() || use->place < mesh.start() || uint64_t(use->place - mesh.start()) + uint64_t(mesh.count() - 1) * use->step + own > mesh.size() || mesh.size() > vertices.size() ||
                mesh.start() > vertices.size() - mesh.size())
                throw std::runtime_error("the mesh that it goes with cannot be read");
        bytes += (mesh.size() + 31) & ~31u;
        meshes.push_back(std::move(mesh));
    }
    if (meshes.empty()) throw std::runtime_error("it is for another model than the one that it goes with");
    vertices.resize((vertices.size() + 31) & ~size_t(31));
    const auto shells = uint32_t(std::min<size_t>(std::min(fur.shells, kMostShells), (kMostVertexBytes - std::min(vertices.size(), kMostVertexBytes)) / bytes));
    if (!shells) throw std::runtime_error("the model that it goes with has no room for fur");

    keep_pictures(game, pixels, [](const std::string&, uint32_t) { return true; });
    const size_t room = room_for(pixels);
    uint32_t most = 1024;
    while (most > 128 && size_t(most) * most * 4 / 3 * shells * meshes.size() > room) most /= 2;
    const auto number = [](const Bytes& from, size_t at) { return std::bit_cast<float>(read_u32(from, at)); };
    const auto put = [](Bytes& to, size_t at, float value) { write_u32(to, at, std::bit_cast<uint32_t>(value)); };

    Scene scene(game);
    std::vector<Picture> pictures;
    std::vector<std::string> names;
    std::list<Bytes> made;
    for (size_t m = 0; m < meshes.size(); ++m) {
        const Mesh& mesh = meshes[m];
        const Mesh::Kind place = *mesh.find(kPlace), normal = *mesh.find(kNormal), uv = *mesh.find(kUv);
        const std::vector<uint32_t> uses = scene.uses_of(mesh.name);
        if (uses.empty()) throw std::runtime_error("the mesh that it goes with is not drawn");
        const Structure::Entry material = material_of(game, game.text(uses[0]));

        // The picture is only of what the mesh has of the whole one.
        std::array<float, 2> low{INFINITY, INFINITY}, high{-INFINITY, -INFINITY};
        for (uint32_t i = 0; i < mesh.count(); ++i)
            for (uint32_t n = 0; n < 2; ++n)
                if (const float value = number(vertices, uv.place + size_t(i) * uv.step + n * 4); std::abs(value) < 100) low[n] = std::min(low[n], value), high[n] = std::max(high[n], value);
        const float wide = std::max({high[0] - low[0], high[1] - low[1], 1e-3f});
        const float strands = wide * fur.scale * float(std::max(fur.strand.width, fur.strand.height));  // pixels of the strands, side by side
        const uint32_t side = std::clamp(std::bit_ceil(uint32_t(std::min(strands, 4096.f))), 64u, most);
        for (uint32_t n = 0; n < 2; ++n) {  // a little room at the edges
            const float more = std::max(high[n] - low[n], 1e-3f) * 2 / float(side);
            low[n] -= more, high[n] += more;
        }
        // Finer strands than the picture can hold would only be a haze: they become thicker.
        const float scale = fur.scale * std::min(1.f, 4 * float(side) / strands);
        const size_t colour_level = fur.colour.level(wide * float(std::max(fur.colour.width, fur.colour.height)) / float(side)), strand_level = fur.strand.level(strands * scale / fur.scale / float(side));

        for (uint32_t shell = 0; shell < shells; ++shell) {
            const uint32_t stands_for = (shell + 1) * fur.shells / shells;  // the last of the shells that this one is for
            const float out = float(stands_for) / float(fur.shells);
            const float cut = out > fur.cut_from && fur.cut_from < 1 ? (out - fur.cut_from) / (1 - fur.cut_from) * (1 - fur.cut_to) : 0, bright = fur.root + (fur.tip - fur.root) * out;
            Bytes sheet(size_t(side) * side * 4);
            for (uint32_t y = 0; y < side; ++y)
                for (uint32_t x = 0; x < side; ++x) {
                    const float u = low[0] + (high[0] - low[0]) * (float(x) + .5f) / float(side), v = low[1] + (high[1] - low[1]) * (float(y) + .5f) / float(side);
                    const auto colour = fur.colour.at(u, v, colour_level);
                    const float alpha = std::clamp(fur.strand.at(u * scale, v * scale, strand_level)[3] - cut, 0.f, 1.f);
                    uint8_t* const to = &sheet[(size_t(y) * side + x) * 4];
                    for (size_t c = 0; c < 3; ++c) to[c] = uint8_t(std::clamp(colour[c] * bright, 0.f, 1.f) * 255 + .5f);
                    to[3] = uint8_t((1 - std::pow(1 - alpha, float(fur.shells) / float(shells))) * 255 + .5f);
                }
            const std::string name = "fur_" + std::to_string(m) + '_' + std::to_string(shell);
            Picture& picture = pictures.emplace_back(Picture{side, side, Picture::kDxt5, Picture::kSeeThrough, {}});
            for (uint32_t size = side;; size /= 2, sheet = halved(sheet, size, size)) {
                picture.sizes.push_back(made.emplace_back(pack_dxt(sheet, size, size, true)));
                if (size < 32) break;
            }
            names.push_back(name);

            const uint32_t start = uint32_t(vertices.size());
            vertices.resize(start + ((size_t(mesh.size()) + 31) & ~size_t(31)));
            std::copy_n(vertices.begin() + mesh.start(), mesh.size(), vertices.begin() + start);
            Vec least, largest;
            least.fill(INFINITY), largest.fill(-INFINITY);
            for (uint32_t i = 0; i < mesh.count(); ++i) {
                const size_t p = start + (place.place - mesh.start()) + size_t(i) * place.step, n = start + (normal.place - mesh.start()) + size_t(i) * normal.step, t = start + (uv.place - mesh.start()) + size_t(i) * uv.step;
                for (size_t c = 0; c < 3; ++c) {
                    const float value = number(vertices, p + c * 4) + number(vertices, n + c * 4) * fur.gap * float(stands_for);
                    if (!std::isfinite(value)) throw std::runtime_error("the mesh that it goes with cannot be read");
                    put(vertices, p + c * 4, value);
                    least[c] = std::min(least[c], value), largest[c] = std::max(largest[c], value);
                }
                for (size_t c = 0; c < 2; ++c) put(vertices, t + c * 4, (number(vertices, t + c * 4) - low[c]) / (high[c] - low[c]));
            }
            std::vector<uint32_t> words = mesh.words;
            words[2] = start;
            scene.add(name, words, least, largest, set_picture(game, copy_material(game, material, name), name, uses));
        }
    }
    scene.write(false);  // on top of the mesh itself
    make_fit(pictures, room);
    Pictures list;
    for (size_t i = 0; i < pictures.size(); ++i) list.add(names[i], pictures[i].width, pictures[i].height, 24, true, pictures[i].sizes);
    add_pictures(game, pixels, list);
    std::vector<std::string> lost{"its fur has the game's own light"};
    if (shells < fur.shells) lost.push_back(std::to_string(shells) + " layers of fur stand for its " + std::to_string(fur.shells));
    return lost;
}

}  // namespace rb2::modloader
