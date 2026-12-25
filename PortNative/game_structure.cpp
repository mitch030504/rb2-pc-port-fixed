#include "game_structure.h"

#include <cmath>

#include "block_pictures.h"
#include "ps3_convert.h"

namespace rb2::modloader {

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

Picture::Kind Picture::kind_of(uint32_t dxgi_format) {
    switch (dxgi_format) {
        case 28: case 29: return kRgba;
        case 71: case 72: return kDxt1;
        case 77: case 78: return kDxt5;
        case 87: case 91: return kBgra;
        case 98: case 99: return kBc7;
        default: return kNone;
    }
}

size_t Picture::bytes(Kind kind, uint32_t width, uint32_t height) {
    if (kind == kRgba || kind == kBgra) return size_t(width) * height * 4;
    return size_t((width + 3) / 4) * ((height + 3) / 4) * (kind == kDxt1 ? 8 : 16);
}

void Picture::add_size(std::span<const uint8_t> data) {
    const uint32_t across = width >> sizes.size(), down = height >> sizes.size();
    // As with the game's own pictures, nothing smaller than a block; the converter would put it elsewhere.
    if (!kind || std::min(across, down) < 4 || (!sizes.empty() && std::min(across, down) < 16) || bytes(kind, across, down) > data.size()) return;
    sizes.push_back(data.first(bytes(kind, across, down)));
}

Bytes halved(const Bytes& pixels, uint32_t width, uint32_t height) {
    Bytes out(size_t(width) * height * 4);
    for (size_t y = 0; y < height; ++y)
        for (size_t x = 0; x < width; ++x)
            for (size_t c = 0; c < 4; ++c) {
                const size_t row = size_t(width) * 8, at = y * 2 * row + x * 8 + c;
                out[(y * width + x) * 4 + c] = uint8_t((pixels[at] + pixels[at + 4] + pixels[at + row] + pixels[at + row + 4] + 2) / 4);
            }
    return out;
}

void make_dxt(Picture& picture, std::list<Bytes>& made) {
    const bool blocks = picture.kind == Picture::kDxt1 || picture.kind == Picture::kDxt5;
    if (!picture.kind || (blocks && picture.alpha != Picture::kBright)) return;
    while (picture.sizes.size() > 1 && std::max(picture.width, picture.height) > 2048) picture.sizes.erase(picture.sizes.begin()), picture.width /= 2, picture.height /= 2;
    uint32_t width = picture.width, height = picture.height;
    const auto from = picture.sizes[0];
    Bytes pixels = picture.kind == Picture::kBc7 ? unpack_bc7(from, width, height) : blocks ? unpack_dxt(from, width, height, picture.kind == Picture::kDxt5) : Bytes(from.begin(), from.end());
    bool clear = false;
    for (size_t i = 0; i < pixels.size(); i += 4) {
        uint8_t* const p = &pixels[i];
        if (picture.kind == Picture::kBgra) std::swap(p[0], p[2]);
        if (picture.alpha == Picture::kIgnored) p[3] = 255;
        if (picture.alpha == Picture::kBright) {
            p[3] = std::max({p[0], p[1], p[2]});
            for (int c = 0; c < 3 && p[3]; ++c) p[c] = uint8_t(p[c] * 255 / p[3]);
        }
        clear |= p[3] < 255;
    }
    picture.kind = clear ? Picture::kDxt5 : Picture::kDxt1;
    picture.sizes.clear();
    for (;;) {
        picture.sizes.push_back(made.emplace_back(pack_dxt(pixels, width, height, clear)));
        if (std::min(width, height) < 32) return;
        width /= 2, height /= 2;
        pixels = halved(pixels, width, height);
    }
}

void make_fit(std::vector<Picture>& pictures, size_t most) {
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
        if (all <= most) return;
        if (!largest) throw std::runtime_error("its pictures are too large for the game");
        largest->sizes.erase(largest->sizes.begin()), largest->width /= 2, largest->height /= 2;
    }
}

void keep_pictures(Structure& game, Bytes& pixels, const std::function<bool(const std::string&, uint32_t)>& keep) {
    Bytes kept;
    std::optional<std::vector<uint32_t>> small;  // stands in for the others, which nothing shows any more
    for (int pass = 0; pass < 2; ++pass)
        for (const auto& entry : game.all("TX2D")) {
            const size_t at = entry[3];
            const uint32_t format = game.get(at + 32) >> 24;
            const bool stays = keep(game.text(entry[2]), format);
            if (pass == 0 && stays) {
                const uint32_t from = game.get(at + 4), size = game.get(at + 12);
                if (from > pixels.size() || size > pixels.size() - from) throw std::runtime_error("the model that it goes with has a picture that is not there");
                kept.resize((kept.size() + 0xfff) & ~size_t(0xfff));
                game.set(at + 4, uint32_t(kept.size()));
                kept.insert(kept.end(), pixels.begin() + from, pixels.begin() + from + size);
                if (!small || size < (*small)[3]) small = game.words(entry[3], 36);
            } else if (pass == 1 && !stays && small) {
                for (size_t i = 0; i < small->size(); ++i) game.set(at + i * 4, (*small)[i]);
            }
        }
    if (!small) throw std::runtime_error("the model that it goes with has no ramp for the light");
    pixels = std::move(kept);
}

void add_pictures(Structure& game, Bytes& pixels, Pictures& pictures) {
    Bytes list = pictures.list.write(), added = std::move(pictures.pixels);
    convert_ps3_textures(list, added, TextureUse::Character);
    pixels.resize((pixels.size() + 0xfff) & ~size_t(0xfff));
    for (const Texture& picture : read_textures(list)) {
        std::vector<uint32_t> words;
        for (size_t i = 0; i < 36; i += 4) words.push_back(read_u32(list, picture.descriptor + i));
        words[1] += uint32_t(pixels.size());
        const uint32_t at = game.add(words);
        game.all("TX2D").push_back({Structure::tag("TX2D"), 0, game.name(picture.name), at, 36, 0, 0, 0});
    }
    pixels.insert(pixels.end(), added.begin(), added.end());
}

Scene::Scene(Structure& game) : game_(game) {
    const auto& scenes = game.all("SCNE");
    for (uint32_t i = 0; !scenes.empty() && i < std::min(scenes[0][5], 64u); ++i)
        if (game.text(game.get(scenes[0][6] + i * 20)) == "[NODES]") nodes_ = scenes[0][6] + i * 20;
    if (nodes_ && game.get(nodes_ + 12)) old_ = game.words(game.get(nodes_ + 16), game.get(nodes_ + 12) * 20);
    if (old_.size() < 5) throw std::runtime_error("the model that it goes with has no scene");
    root_ = old_[old_.size() - 5];
    if (game.all("SHAP").empty()) throw std::runtime_error("the model that it goes with has no shape");
    const Structure::Entry shape = game.all("SHAP").back();
    shape_rows_ = game.words(shape[6], shape[5] > 16 ? 0 : shape[5] * 20);
}

std::optional<size_t> Scene::material_row(const std::string& mesh) const {
    for (size_t row = 0; row + 5 <= old_.size(); row += 5) {
        if (old_[row + 2] < 12 || !old_[row + 3] || game_.text(game_.get(old_[row + 1] + 4)) != "mesh" || game_.text(game_.get(old_[row + 1] + 8)) != mesh) continue;
        for (uint32_t i = 0; i < std::min(old_[row + 3], 64u); ++i)
            if (const size_t at = old_[row + 4] + i * 20; game_.text(game_.get(at)) == "[MATERIAL]") return at;
    }
    return {};
}

std::vector<uint32_t> Scene::uses_of(const std::string& mesh) const {
    const auto row = material_row(mesh);
    std::vector<uint32_t> uses = row ? game_.words(game_.get(*row + 4), std::min(game_.get(*row + 8), 256u)) : std::vector<uint32_t>();
    if (row && uses.size() < 6) throw std::runtime_error("the model that it goes with has a mesh without a material");
    return uses;
}

void Scene::set_uses(const std::string& mesh, const std::vector<uint32_t>& uses) {
    const size_t row = material_row(mesh).value();
    game_.set(row + 4, game_.add(uses)), game_.set(row + 8, uint32_t(uses.size() * 4));
}

void Scene::add(const std::string& name, const std::vector<uint32_t>& vbuf, const Vec& low, const Vec& high, const std::vector<uint32_t>& uses) {
    const auto bits = [](float number) { return std::bit_cast<uint32_t>(number); };
    const uint32_t shape_name = game_.name(name + "Shape"), mesh_name = game_.name(name + "Shape:" + name), node = game_.name("|model|" + name), mesh_node = game_.name("|model|" + name + ":" + name);
    game_.all("VBUF").push_back({Structure::tag("VBUF"), 0, mesh_name, game_.add(vbuf), 32, 0, 0, 0});
    const uint32_t shape = game_.add({bits((low[0] + high[0]) / 2), bits((low[1] + high[1]) / 2), bits((low[2] + high[2]) / 2), bits(1), bits(low[0]), bits(low[1]), bits(low[2]), bits(1),
                                      bits(high[0]), bits(high[1]), bits(high[2]), bits(1)});
    const uint32_t shape_rows = game_.add(shape_rows_);
    game_.all("SHAP").push_back({Structure::tag("SHAP"), 0, shape_name, shape, 48, uint32_t(shape_rows_.size() / 5), shape_rows, 0});
    const uint32_t uses_at = game_.add(uses), use = game_.add({game_.name("[MATERIAL]"), uses_at, uint32_t(uses.size() * 4), 0, 0});
    const uint32_t is_mesh = game_.add({1, game_.name("mesh"), mesh_name, 0, node}), is_shape = game_.add({1, game_.name("shape"), shape_name, 0, root_});
    added_.insert(added_.end(), {mesh_node, is_mesh, 20, 1, use, node, is_shape, 20, 0, 0});
}

void Scene::write(bool first) {
    std::vector<uint32_t> rows = old_;
    rows.insert(first ? rows.begin() : rows.end() - 5, added_.begin(), added_.end());  // the root stays last
    const uint32_t at = game_.add(rows);
    game_.set(nodes_ + 12, uint32_t(rows.size() / 5)), game_.set(nodes_ + 16, at);
}

std::vector<Matrix> rest_of(Structure& game) {
    const auto& skeleton = game.all("BONE");
    if (skeleton.empty()) throw std::runtime_error("the model that it goes with has no bones");
    const size_t at = skeleton[0][3];
    const uint32_t count = game.get(at + 4), places = game.get(at + 20);
    std::vector<Matrix> out;
    for (size_t bone = 0; bone < count; ++bone)
        for (size_t i = 0; auto& number : out.emplace_back()) number = game.number(at + places + bone * 64 + i++ * 4);
    return out;
}

}  // namespace rb2::modloader
