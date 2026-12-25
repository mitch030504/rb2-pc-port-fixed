#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <map>
#include <stdexcept>
#include <tuple>

#include "other_model.h"
#include "sz_file.h"

namespace rb2::modloader {
namespace {

// What Unreal Engine's shaders for characters call their inputs.
enum : uint32_t { kPlace = 0, kNormal = 2, kBones = 3, kWeights = 4, kUv = 5, kMoreBones = 14, kMoreWeights = 15 };

struct Form {
    enum { kFloat, kHalf, kSigned, kUnsigned, kNumber } kind = kFloat;
    uint32_t numbers = 0, bytes = 0;  // how many, and of one
};
Form form_of(uint32_t dxgi_format) {
    switch (dxgi_format) {
        case 2: return {Form::kFloat, 4, 4};
        case 6: return {Form::kFloat, 3, 4};
        case 16: return {Form::kFloat, 2, 4};
        case 10: return {Form::kHalf, 4, 2};
        case 34: return {Form::kHalf, 2, 2};
        case 11: return {Form::kUnsigned, 4, 2};
        case 28: return {Form::kUnsigned, 4, 1};
        case 13: return {Form::kSigned, 4, 2};
        case 31: return {Form::kSigned, 4, 1};
        case 12: return {Form::kNumber, 4, 2};
        case 30: return {Form::kNumber, 4, 1};
        default: return {};
    }
}

struct Column {
    const uint8_t* data = nullptr;
    uint32_t stride = 0;
    Form form;
    explicit operator bool() const { return data; }
    std::array<float, 4> at(uint32_t vertex) const {
        std::array<float, 4> out{};
        const uint8_t* from = data + size_t(vertex) * stride;
        for (uint32_t i = 0; i < form.numbers; ++i, from += form.bytes) {
            uint32_t bits = 0;
            std::memcpy(&bits, from, form.bytes);
            const float most = float((1ull << (form.bytes * 8 - (form.kind == Form::kSigned))) - 1);
            const int32_t with_sign = form.bytes == 1 ? int8_t(bits) : int16_t(bits);
            out[i] = form.kind == Form::kFloat ? std::bit_cast<float>(bits) : form.kind == Form::kHalf ? half_float(uint16_t(bits)) : form.kind == Form::kSigned ? std::max(float(with_sign) / most, -1.f)
                     : form.kind == Form::kUnsigned ? float(bits) / most : float(bits);
        }
        return out;
    }
};

// `least`: how many vertices all the columns so far have.
Column column_of(const SzFile::Draw& draw, uint32_t what, uint32_t& least) {
    const auto input = std::ranges::find(draw.inputs, what, &SzFile::Input::what);
    if (input == draw.inputs.end() || input->list >= draw.lists.size()) return {};
    const Form form = form_of(input->format);
    const auto list = draw.lists[input->list];
    const uint32_t stride = draw.strides[input->list], size = form.numbers * form.bytes;
    if (!size || !stride || input->place > list.size() || size > list.size() - input->place) return {};
    least = std::min(least, uint32_t(std::min<size_t>((list.size() - input->place - size) / stride + 1, 1 << 24)));
    return {list.data() + input->place, stride, form};
}

std::vector<uint32_t> triangles_of(const SzFile::Draw& draw, uint32_t vertices) {
    const size_t there = draw.order.size() / 4;
    std::vector<uint32_t> order;
    if (draw.order.empty()) {
        for (uint32_t i = 0; i < std::min(draw.vertices, 3'000'000u); ++i) order.push_back(i);
    } else {
        const size_t count = draw.count ? draw.count : there - std::min<size_t>(draw.first, there);
        if (draw.first > there || count > there - draw.first) throw std::runtime_error("a draw of it needs something that is not there");
        order.resize(count);
        std::memcpy(order.data(), draw.order.data() + size_t(draw.first) * 4, count * 4);
    }
    if (draw.strip) {
        std::vector<uint32_t> list;
        size_t since = 0;
        for (size_t i = 0; i < order.size(); ++i, ++since) {
            if (order[i] == kNoBone) {  // here a new one begins
                since = size_t(-1);
                continue;
            }
            if (since < 2) continue;
            const uint32_t a = order[i - 2], b = order[i - 1], c = order[i];
            if (a != b && b != c && a != c) list.insert(list.end(), {since % 2 ? b : a, since % 2 ? a : b, c});
        }
        order = std::move(list);
    }
    if (std::ranges::any_of(order, [&](uint32_t i) { return i >= vertices; })) throw std::runtime_error("it needs a vertex that is not there");
    return order;
}

}  // namespace

float half_float(uint16_t bits) {
    const int size = bits >> 10 & 31;
    const float part = float(bits & 1023), value = size == 0 ? std::ldexp(part, -24) : size == 31 ? NAN : std::ldexp(1024 + part, size - 25);
    return bits & 0x8000 ? -value : value;
}

std::vector<std::pair<uint32_t, Matrix>> sz_followed(const SzFile& file, const std::vector<Matrix>& rest) {
    std::vector<std::pair<uint32_t, Matrix>> out;
    const std::vector<Matrix> own = file.rest();
    for (size_t i = 0; i < own.size(); ++i) {
        if (!file.follow.empty() && file.follow[i].node < rest.size()) {
            out.emplace_back(file.follow[i].node, file.follow[i].matrix);
            continue;
        }
        const uint32_t parent = file.bones[i].parent;
        const auto back = file.follow.empty() || parent == kNoBone ? std::nullopt : inverse(own[parent]);
        if (back) {  // stays still against the one above it
            out.emplace_back(out[parent].first, times(times(own[i], *back), out[parent].second));
            continue;
        }
        // An older file does not say which bone of the game it goes with: a guess, the nearest one when both are at rest.
        const Matrix place = times(own[i], file.to_game);
        uint32_t best = 0;
        float least = INFINITY;
        for (uint32_t n = 0; n < rest.size(); ++n)
            if (const float off = std::hypot(rest[n][12] - place[12], rest[n][13] - place[13], rest[n][14] - place[14]); off < least) least = off, best = n;
        out.emplace_back(best, times(place, rest.empty() ? Matrix{} : inverse(rest[best]).value_or(Matrix{})));
    }
    return out;
}

Source read_sz_model(const Bytes& file, const std::vector<Matrix>& rest) {
    const SzFile sz = read_sz_file(file);
    Source model;
    if (sz.follow.empty() && !sz.bones.empty()) model.lost.push_back("it does not say which bones of the game move it, so the nearest ones do");
    const auto followed = sz_followed(sz, rest);

    // The same mesh may be drawn several times, for its outline or its shadow: only the draw that looks most like its colours counts.
    struct Chosen {
        size_t draw;
        int worth;
    };
    std::map<std::tuple<const uint8_t*, const uint8_t*, uint32_t, uint32_t>, Chosen> chosen;
    size_t dark = 0;
    for (size_t i = 0; i < sz.draws.size(); ++i) {
        const SzFile::Draw& draw = sz.draws[i];
        const auto place = std::ranges::find(draw.inputs, uint32_t(kPlace), &SzFile::Input::what);
        if (place == draw.inputs.end() || place->list >= draw.lists.size()) continue;
        if (draw.blend == SzFile::Draw::kMultiply) {
            ++dark;
            continue;
        }
        const int worth = (draw.picture >= 0 && sz.pictures[size_t(draw.picture)].kind ? 2 : 0) + (draw.blend == SzFile::Draw::kSolid);
        const auto [known, added] = chosen.try_emplace({draw.order.data(), draw.lists[place->list].data(), draw.first, draw.count}, i, worth);
        if (!added && worth > known->second.worth) known->second = {i, worth};
    }
    if (dark) model.lost.push_back(std::to_string(dark) + " of its " + std::to_string(sz.draws.size()) + " draws only darken what is behind them, which is left out");

    std::map<std::pair<int32_t, Picture::Alpha>, int32_t> pictures;
    std::vector<size_t> draws;
    for (const auto& [mesh, is] : chosen) draws.push_back(is.draw);
    std::ranges::sort(draws);
    for (const size_t i : draws) {
        const SzFile::Draw& draw = sz.draws[i];
        uint32_t vertices = kNoBone;
        const Column place = column_of(draw, kPlace, vertices), normal = column_of(draw, kNormal, vertices), uv = column_of(draw, kUv, vertices);
        if (!place) continue;
        std::array<Column, 2> which{column_of(draw, kBones, vertices), column_of(draw, kMoreBones, vertices)}, weight{column_of(draw, kWeights, vertices), column_of(draw, kMoreWeights, vertices)};
        const uint32_t first_bone = uint32_t(model.bones.size()), bones = uint32_t(sz.binds[i].size());
        for (const SzFile::Bind& bind : sz.binds[i]) model.bones.push_back({kNoBone, followed[bind.bone].first, times(bind.matrix, followed[bind.bone].second)});
        const std::vector<uint32_t> triangles = triangles_of(draw, vertices);
        model.submeshes.push_back({uint32_t(model.indices.size()), uint32_t(triangles.size()), [=](uint32_t number) {
                                       Corner out;
                                       const auto p = place.at(number), n = normal ? normal.at(number) : std::array<float, 4>{}, t = uv ? uv.at(number) : std::array<float, 4>{};
                                       const bool packed = normal && normal.form.kind == Form::kUnsigned;
                                       for (size_t a = 0; a < 3; ++a) out.place[a] = p[a], out.normal[a] = packed ? n[a] * 2 - 1 : n[a];
                                       out.uv = {t[0], t[1]};
                                       out.bone.fill(bones ? first_bone : kNoBone);
                                       for (size_t set = 0; set < 2; ++set) {
                                           if (!which[set] || !weight[set]) continue;
                                           const auto b = which[set].at(number), w = weight[set].at(number);
                                           for (size_t a = 0; a < 4; ++a)
                                               if (b[a] >= 0 && b[a] < float(bones)) out.bone[set * 4 + a] = first_bone + uint32_t(b[a]), out.weight[set * 4 + a] = w[a];
                                       }
                                       return out;
                                   }});
        model.indices.insert(model.indices.end(), triangles.begin(), triangles.end());
        Material material{.both_sides = true};  // the original leaves nothing out that is seen from behind
        if (draw.picture >= 0 && sz.pictures[size_t(draw.picture)].kind) {
            const Picture::Alpha alpha = draw.blend == SzFile::Draw::kSolid ? Picture::kIgnored : draw.blend == SzFile::Draw::kAdd ? Picture::kBright : Picture::kSeeThrough;
            const auto [known, added] = pictures.try_emplace({draw.picture, alpha}, int32_t(model.pictures.size()));
            if (added) model.pictures.push_back(sz.pictures[size_t(draw.picture)]), model.pictures.back().alpha = alpha;
            material.picture = known->second;
        }
        model.parts.push_back({uint32_t(model.materials.size()), uint32_t(model.submeshes.size() - 1), 1});
        model.materials.push_back(material);
    }
    model.lost.push_back("its shaders are for a newer graphics card, so it has only its colours and the game's own light");
    return model;
}

}  // namespace rb2::modloader
