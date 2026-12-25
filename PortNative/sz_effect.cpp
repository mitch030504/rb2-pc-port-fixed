#include "sz_effect.h"

#include <algorithm>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <utility>

namespace rb2::modloader {
namespace {

constexpr uint32_t kThisView = uint32_t(-2), kThisDraw = uint32_t(-3), kSide = 64;
// How many steps programs may do for one picture of the game: to make pictures again (some 3 ms), to make them for the first time, and all together.
constexpr uint32_t kAgain = 24'000, kFirst = 48'000, kSteps = 1 << 20, kStepsAtOnce = 1 << 16;
constexpr size_t kMostCorners = 1 << 22, kMostVertices = 1 << 18, kMostPictures = 1024;

Vec minus(const Vec& a, const Vec& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Vec along(const Vec& from, const Vec& to, float by) { return {from[0] + to[0] * by, from[1] + to[1] * by, from[2] + to[2] * by}; }
float dot(const Vec& a, const Vec& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vec cross(const Vec& a, const Vec& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
Vec unit(const Vec& v, const Vec& otherwise) {
    const float length = std::sqrt(dot(v, v));
    return length > 1e-12f ? Vec{v[0] / length, v[1] / length, v[2] / length} : otherwise;
}
Vec row(const Matrix& m, size_t i) { return {m[i * 4], m[i * 4 + 1], m[i * 4 + 2]}; }
Matrix from_rows(const Vec& x, const Vec& y, const Vec& z, const Vec& place) { return {x[0], x[1], x[2], 0, y[0], y[1], y[2], 0, z[0], z[1], z[2], 0, place[0], place[1], place[2], 1}; }
bool is_finite(const Matrix& m) { return std::ranges::all_of(m, [](float number) { return std::isfinite(number); }); }

// Only the way that it faces is kept of what the effect is for.
Matrix upright(const Matrix& place) {
    const float length = std::hypot(place[8], place[10]);
    const float x = length < 1e-4f ? 0 : place[8] / length, z = length < 1e-4f ? 1 : place[10] / length;
    return from_rows({z, 0, -x}, {0, 1, 0}, {x, 0, z}, row(place, 3));
}

// What the original does with the sum of an effect's light before it goes on the screen.
float toned(float light, float exposure, float gamma) {
    const float c = std::max(light, 0.f) * exposure;
    if (!(c < 1e6f)) return 1;
    return std::pow(std::clamp(c * (2.51f * c + 0.03f) / (c * (2.43f * c + 0.59f) + 0.14f), 0.f, 1.f), 1 / gamma);
}

}  // namespace

struct SzEffect::Camera {
    Vec right, up, forward, at;
};

struct SzEffect::Baked {
    int32_t picture = -1;
    uint32_t turn = 0, steps = 0;  // when it was made, and how much work that was
    uint64_t key = 0;
    std::array<float, 4> colour{}, area{};  // that it was made for
    bool inside = false;                    // whether it is only for the uv of `area`; if not, it repeats
};

struct SzEffect::Template {
    const ShaderCode *vertices = nullptr, *pixels = nullptr;
    ShaderData for_vertices, for_pixels;
    std::vector<uint32_t> numbers, order;  // the vertices that it uses, and which three of these make a triangle
    struct From {                          // where the program for the pixels gets a number
        enum { kOutput, kColour, kPlace, kDepth, kFront } what;
        uint32_t place, part, from, from_part;
    };
    std::vector<From> links;
    std::vector<uint32_t> rows;  // of the view that the pixels need
    uint32_t view_slot = kNoBone;
    int32_t place = -1, colour = -1, uv = -1;  // outputs for the vertices
    std::array<bool, 4> coloured{};            // which parts of the colour the pixels need
    std::vector<Baked> baked;                  // one for each time that it is drawn in one picture of the game
    uint32_t turn = 0, used = 0;
};

SzEffect::~SzEffect() = default;

SzEffect::SzEffect(Bytes file, std::string_view tune) : file_(std::move(file)), tables_(read_sz_tables(file_)) {
    const std::pair<std::string_view, float*> known[] = {{"exposure", &exposure_}, {"gamma", &gamma_}, {"pre_exposure", &tables_.exposure}, {"erase", &erase_}, {"erase_r", &erase_colour_[0]}, {"erase_g", &erase_colour_[1]},
        {"erase_b", &erase_colour_[2]}, {"erase_margin", &erase_margin_}, {"dim", &dim_}, {"dim_start", &dim_start_}, {"dim_end", &dim_end_}, {"dim_ramp", &dim_ramp_}, {"dim_r", &dim_colour_[0]}, {"dim_g", &dim_colour_[1]}, {"dim_b", &dim_colour_[2]}};
    while (!tune.empty()) {
        const std::string_view line = tune.substr(0, tune.find('\n'));
        tune.remove_prefix(std::min(line.size() + 1, tune.size()));
        const auto trimmed = [](std::string_view text) {
            const size_t first = text.find_first_not_of(" \t\r"), last = text.find_last_not_of(" \t\r");
            return first == text.npos ? std::string_view() : text.substr(first, last - first + 1);
        };
        const size_t equals = line.find('=');
        if (equals == line.npos || trimmed(line).starts_with('#')) continue;
        const auto to = std::ranges::find(known, trimmed(line.substr(0, equals)), &std::pair<std::string_view, float*>::first);
        const std::string_view text = trimmed(line.substr(equals + 1));
        float value = 0;
        if (to != std::end(known) && std::from_chars(text.data(), text.data() + text.size(), value).ec == std::errc() && std::isfinite(value)) *to->second = value;
    }
    if (!(exposure_ > 0)) exposure_ = 1;
    if (!(gamma_ > 0)) gamma_ = 2.2f;
    if (!is_finite(tables_.to_game) || !std::isfinite(tables_.exposure)) throw std::runtime_error("it has a number that is none");
    scale_ = std::sqrt(dot(row(tables_.to_game, 0), row(tables_.to_game, 0)));
    for (const auto& frame : tables_.frames)
        if (!std::isfinite(frame.place[0] + frame.place[1] + frame.place[2])) throw std::runtime_error("it has a number that is none");
    for (uint32_t i = 0; i < tables_.ranges.size(); ++i) tables_.blob(i);  // all of them are there
    for (const SzTables::Draw& from : tables_.draws) {
        Template& to = templates_.emplace_back();
        try {
            prepare(from, to);
        } catch (const std::runtime_error& error) {
            to.vertices = nullptr;
            refuse(error.what());
        }
    }
}

void SzEffect::refuse(const std::string& why) {
    if (!std::ranges::contains(refused_, why)) refused_.push_back(why);
}

const ShaderCode* SzEffect::code(uint32_t blob, bool for_pixels) {
    const auto [at, added] = codes_.try_emplace(blob);
    if (added) {
        const auto bytes = tables_.blob(blob);
        if ((code_ += bytes.size()) > 1 << 24) throw std::runtime_error("its programs are too long");
        at->second = std::make_unique<ShaderCode>(bytes);
    }
    if (!at->second || at->second->for_pixels != for_pixels) throw std::runtime_error("a program of it is broken");
    return at->second.get();
}

const ShaderPicture* SzEffect::shader_picture(uint32_t number) {
    const auto [at, added] = shader_pictures_.try_emplace(number);
    if (at->second) return at->second.get();
    const SzTables::Picture& from = tables_.pictures[number];
    if (!added || !from.width || !from.height || from.width > 8192 || from.height > 8192 || from.sizes.empty()) throw std::runtime_error("a picture of it is broken");
    auto out = std::make_unique<ShaderPicture>();
    out->full_width = from.width, out->full_height = from.height;
    size_t size = 0;
    const uint32_t longest = std::max(from.width, from.height), most = kSide * 2;  // what is made with it is not finer
    while (size + 1 < from.sizes.size() && longest >> size > most) ++size;
    const uint32_t width = std::max(from.width >> size, 1u), height = std::max(from.height >> size, 1u);
    const std::span<const uint8_t> data = tables_.blob(from.sizes[size]);
    const uint32_t bytes = from.format == 28 || from.format == 87 ? 0 : dxgi_value_size(from.format);
    Bytes plain, green;
    if (bytes) {
        if (data.size() / bytes / width < height) throw std::runtime_error("a picture ends too early");
    } else if (from.format == 83) {  // BC5: two times BC4
        Bytes one[2];
        for (size_t i = 0; i < data.size(); ++i) one[i / 8 % 2].push_back(data[i]);
        plain = effect_picture(one[0], 80, width, height), green = effect_picture(one[1], 80, width, height);
    } else {
        plain = effect_picture(data, int32_t(from.format), width, height);
    }
    std::array<float, 256> light;
    for (size_t i = 0; i < 256; ++i) light[i] = !is_sz_colour(from.format) ? float(i) / 255 : i < 11 ? float(i) / 255 / 12.92f : std::pow((float(i) / 255 + 0.055f) / 1.055f, 2.4f);
    const auto pixel = [&](size_t i) -> std::array<float, 4> {
        if (bytes) return std::bit_cast<std::array<float, 4>>(dxgi_value(data, i * bytes, from.format));
        if (from.format == 80 || from.format == 83) return {light[plain[i * 4]], green.empty() ? 0 : light[green[i * 4]], 0, 1};
        return {light[plain[i * 4]], light[plain[i * 4 + 1]], light[plain[i * 4 + 2]], float(plain[i * 4 + 3]) / 255};
    };
    const uint32_t by = (std::max(width, height) + most - 1) / most;  // pixels that become one
    out->width = std::max(width / by, 1u), out->height = std::max(height / by, 1u);
    for (uint32_t y = 0; y < out->height; ++y)
        for (uint32_t x = 0; x < out->width; ++x) {
            const uint32_t right = std::min((x + 1) * by, width), bottom = std::min((y + 1) * by, height);
            auto& sum = out->pixels.emplace_back();
            for (uint32_t j = y * by; j < bottom; ++j)
                for (uint32_t i = x * by; i < right; ++i)
                    for (size_t c = 0; c < 4; ++c) sum[c] += pixel(size_t(j) * width + i)[c] / float((right - x * by) * (bottom - y * by));
        }
    return (at->second = std::move(out)).get();
}

int32_t SzEffect::plain_picture(int32_t number) {
    if (number < 0) return -1;
    const auto [at, added] = plain_pictures_.try_emplace(number, -1);
    if (!added) return at->second;
    const SzTables::Picture& from = tables_.pictures[size_t(number)];
    if (from.sizes.empty()) return -1;
    pictures_.push_back({fit_picture(effect_picture(tables_.blob(from.sizes[0]), int32_t(from.format), from.width, from.height), from.width, from.height, 256), 1});
    return at->second = int32_t(pictures_.size() - 1);
}

ShaderData SzEffect::data_for(const SzTables::Draw& from, const ShaderCode& code) {
    const bool for_pixels = code.for_pixels;
    // The scene is not here for an effect to fade into it: it is far away.
    static const ShaderPicture kFar{1, 1, 4, 4, {{1e-6f, 0, 0, 1}}};
    ShaderData out;
    for (size_t i = 0; i < 6; ++i) out.numbers[i] = tables_.blob(from.numbers[i + for_pixels * 6]);
    for (size_t i = 0; i < 16; ++i) {
        const SzTables::List& list = from.values[i + for_pixels * 16];
        const std::span<const uint8_t> bytes = tables_.blob(list.blob);
        out.lists[i] = {bytes.subspan(std::min<size_t>(list.at, bytes.size())), list.stride, list.format};
        out.lists[i].bytes = out.lists[i].bytes.first(std::min<size_t>(list.size, out.lists[i].bytes.size()));
        const uint32_t picture = from.pictures[i + for_pixels * 16];
        if (for_pixels && from.masks[0] >> i & 1) out.pictures[i] = &kFar;
        else if (picture < tables_.pictures.size() && out.lists[i].bytes.empty() && code.uses_picture(uint32_t(i))) out.pictures[i] = shader_picture(picture);
    }
    return out;
}

void SzEffect::prepare(const SzTables::Draw& from, Template& to) {
    const SzTables::Program& program = tables_.programs[from.program];
    const ShaderCode* vertices = code(program.vertices, false);
    const auto place_of = [&](std::string_view name, uint32_t index) {
        const auto* found = ShaderCode::find(vertices->outputs, name, index);
        return found ? int32_t(found->place) : -1;
    };
    to.place = place_of("SV_Position", 0), to.colour = place_of("COLOR", 0);
    for (uint32_t i = 0; i < 8 && to.uv < 0; ++i) to.uv = place_of("TEXCOORD", i);
    if (to.place < 0) throw std::runtime_error("a program of it gives no places");
    to.for_vertices = data_for(from, *vertices);
    for (const auto& input : program.inputs)
        if (input.list < 4 && !dxgi_value_size(input.format)) throw std::runtime_error("its vertices have format " + std::to_string(input.format) + ", which is not known here");

    const std::span<const uint8_t> order = tables_.blob(from.order);
    const size_t there = order.size() / 4, count = order.empty() ? from.vertices : from.count ? from.count : there - std::min<size_t>(from.first, there);
    if (!order.empty() && (from.first > there || count > there - from.first)) throw std::runtime_error("a draw of it needs something that is not there");
    if (count > kMostCorners || (corners_ += count * (from.strip ? 3 : 1)) > kMostCorners) throw std::runtime_error("it has too many triangles");
    std::vector<uint32_t> all(count);
    if (order.empty()) for (uint32_t i = 0; i < count; ++i) all[i] = i;
    else if (count) std::memcpy(all.data(), order.data() + size_t(from.first) * 4, count * 4);
    to.numbers = all;
    std::ranges::sort(to.numbers);
    to.numbers.erase(std::ranges::unique(to.numbers).begin(), to.numbers.end());
    for (uint32_t& number : all) number = uint32_t(std::ranges::lower_bound(to.numbers, number) - to.numbers.begin());
    for (size_t i = 0; i + 2 < count; i += from.strip ? 1 : 3)
        if (all[i] != all[i + 1] && all[i + 1] != all[i + 2] && all[i] != all[i + 2]) to.order.insert(to.order.end(), {all[i], all[i + 1], all[i + 2]});
    to.vertices = vertices;

    try {  // What follows is only for the colours.
        const ShaderCode* pixels = code(program.pixels, true);
        to.for_pixels = data_for(from, *pixels);
        for (uint32_t i = 6; i < 12; ++i)
            if (from.numbers[i] == kThisView) to.view_slot = i - 6;
        if (to.view_slot != kNoBone) to.rows = pixels->rows_read(to.view_slot);
        for (const ShaderCode::Value& input : pixels->inputs)
            for (uint32_t part = 0; part < 4; ++part) {
                if (!(input.mask >> part & 1)) continue;
                using From = Template::From;
                if (ShaderCode::find({&input, 1}, "SV_Position", 0)) to.links.push_back({part < 3 ? From::kPlace : From::kDepth, input.place, part, 0, part});
                else if (ShaderCode::find({&input, 1}, "SV_IsFrontFace", 0)) to.links.push_back({From::kFront, input.place, part, 0, 0});
                else if (ShaderCode::find({&input, 1}, "COLOR", 0)) to.links.push_back({From::kColour, input.place, part, 0, part}), to.coloured[part] = true;
                else if (const auto* output = ShaderCode::find(vertices->outputs, input.name, input.index)) to.links.push_back({From::kOutput, input.place, part, output->place, part});
            }
        to.pixels = pixels;
    } catch (const std::runtime_error& error) {
        refuse(error.what());
    }
}

SzEffect::Numbers SzEffect::numbers_for(const Matrix& world, const Camera& camera, float frame) const {
    Numbers out{};
    const auto put = [&](size_t at, std::initializer_list<float> numbers) { std::ranges::copy(numbers, out.begin() + ptrdiff_t(at / 4)); };
    const auto put_matrix = [&](size_t at, const Matrix& m) { std::ranges::copy(m, out.begin() + ptrdiff_t(at / 4)); };
    const float by = scale_ > 0 ? 1 / scale_ : 1;
    const Matrix to_view = times(times(world, inverse(from_rows(camera.right, camera.up, camera.forward, camera.at)).value_or(Matrix{})), {by, 0, 0, 0, 0, by, 0, 0, 0, 0, by, 0, 0, 0, 0, 1});
    const Matrix from_view = inverse(to_view).value_or(Matrix{}), from_world = inverse(world).value_or(Matrix{});
    // The place on the screen comes from the first one. With the matrix to the game's world there, that place is one in the world.
    put_matrix(0x000, world), put_matrix(0x200, times(from_view, world)), put_matrix(0x300, from_world);
    put_matrix(0x0c0, to_view), put_matrix(0x180, to_view), put_matrix(0x100, from_view), put_matrix(0x140, from_view);
    const auto way = [&](const Vec& v) { return unit(moved(v, from_world, 0), {0, 0, 1}); };
    const Vec forward = way(camera.forward), up = way(camera.up), right = way(camera.right), at = moved(minus(camera.at, row(world, 3)), from_world, 0);
    size_t offset = 0x420;
    for (const Vec& v : {forward, up, right, up, right}) put(offset, {v[0], v[1], v[2], 0}), offset += 16;
    put(0x478, {1, 0, 0.5f, -0.5f, 0.5f, 0.5f});
    put(0x490, {at[0], at[1], at[2], 0});
    // shortcut: a camera that sees 90 degrees across and the size of the console's picture; needed right by effects that keep a size on the screen.
    put(0x7f0, {1.5707964f, 1.0247795f});
    put(0x810, {1280, 720, 1.f / 1280, 1.f / 720});
    put(0x880, {1, 1, tables_.exposure, 1});
    put(0x8f0, {frame / 60, frame / 60, frame / 60, 0});
    out[0x46c] = std::bit_cast<float>(64);
    return out;
}

std::vector<SzDraw> SzEffect::draw(float frame, const SzView& view) {
    if (!(frame >= 0 && frame < frames()) || !is_finite(view.place) || !is_finite(view.view)) return {};
    const SzTables::Frame& now = tables_.frames[size_t(frame)];
    const auto from_view = inverse(view.view);
    const Matrix place = upright(view.place), world = times(tables_.to_game, place);
    if (now.draws.empty() || !from_view || !is_finite(world)) return {};

    Camera camera;
    camera.at = row(*from_view, 3), camera.forward = unit(row(*from_view, 2), {0, 0, 1});
    if (dot(camera.forward, minus(row(place, 3), camera.at)) < 0) camera.forward = {-camera.forward[0], -camera.forward[1], -camera.forward[2]};
    camera.right = unit(cross(unit(row(*from_view, 1), {0, 1, 0}), camera.forward), {1, 0, 0}), camera.up = cross(camera.forward, camera.right);
    const auto by_scale = [&](const Vec& v) { return Vec{v[0] * scale_, v[1] * scale_, v[2] * scale_}; };
    const Matrix with_camera = from_rows(by_scale(camera.forward), by_scale(camera.right), by_scale(camera.up), camera.at);
    if (!is_finite(with_camera)) return {};
    const Numbers numbers[2] = {numbers_for(world, camera, frame), numbers_for(with_camera, camera, frame)};

    std::vector<SzDraw> out;
    const auto cover = [&](float distance, const std::array<float, 3>& colour, float alpha, bool tests_depth) {
        SzDraw& draw = out.emplace_back();
        const Vec middle = along(camera.at, camera.forward, distance);
        for (const auto& [x, y] : {std::pair(-1, -1), {1, -1}, {1, 1}, {-1, -1}, {1, 1}, {-1, 1}})
            draw.corners.push_back({along(along(middle, camera.right, float(x) * distance * 8), camera.up, float(y) * distance * 8), {colour[0], colour[1], colour[2], alpha}, {}});
        draw.tests_depth = tests_depth;
    };
    const float away = dot(camera.forward, minus(row(place, 3), camera.at));
    if (erase_ != 0 && now.flags & 1)  // hides the stage behind the effect
        if (const float distance = std::max(dot(camera.forward, minus(moved(now.place, world, 1), camera.at)), away) + erase_margin_; distance > 0 && std::isfinite(distance)) cover(distance, erase_colour_, 1, true);
    if (dim_ > 0 && frame >= dim_start_ && frame < dim_end_) {
        const float ramp = std::max(dim_ramp_, 1.f), part = std::clamp(std::min((frame - dim_start_) / ramp, (dim_end_ - frame) / ramp), 0.f, 1.f);
        if (part > 0) cover(std::max(away, 1.f), dim_colour_, std::min(dim_ * part, 1.f), false);
    }

    ++turn_;
    // When more pictures change than can be made again in time, each has to wait for its turn.
    wait_ = (stale_ + kAgain - 1) / kAgain, stale_ = 0, again_ = kAgain, first_ = kFirst;
    uint32_t steps = kSteps;
    for (const bool solid : {true, false})
        for (const SzTables::Now& draw : now.draws) {
            if (draw.draw >= templates_.size() || draw.blob >= tables_.ranges.size() || !draw.copies || (tables_.draws[draw.draw].blend == 3) != solid || !templates_[draw.draw].vertices) continue;
            const bool to_camera = tables_.draws[draw.draw].to_camera;
            work_.steps = steps;
            try {
                add(draw, camera, numbers[to_camera], out);
            } catch (const std::runtime_error& error) {
                templates_[draw.draw].vertices = nullptr;
                refuse(error.what());
            }
            steps = work_.steps;
        }
    return out;
}

void SzEffect::add(const SzTables::Now& now, const Camera& camera, const Numbers& numbers, std::vector<SzDraw>& out) {
    Template& what = templates_[now.draw];
    const SzTables::Draw& from = tables_.draws[now.draw];
    const std::span<const uint8_t> own = tables_.blob(now.blob), view(reinterpret_cast<const uint8_t*>(numbers.data()), sizeof numbers);
    const size_t each = what.numbers.size(), all = each * std::min<size_t>(now.copies, kMostVertices);
    if (!each || what.order.empty()) return;
    if (all > kMostVertices || now.copies > kMostVertices || what.order.size() * now.copies > kMostVertices * 4) throw std::runtime_error("a draw of it has too many triangles");

    // The last of the slots gets it, as in the original.
    const auto with_own = [&](ShaderData data, bool for_pixels) {
        uint32_t slot = 6;
        for (uint32_t i = 0; i < 6; ++i)
            if (from.numbers[i + for_pixels * 6] == kThisView) slot = i;
        if (slot < 6) data.numbers[slot] = view;
        for (uint32_t i = 0; i < 16; ++i)
            if (const SzTables::List& list = from.values[i + for_pixels * 16]; list.blob == kThisDraw && list.at <= own.size()) data.lists[i].bytes = own.subspan(list.at, std::min<size_t>(list.size, own.size() - list.at));
        return data;
    };
    std::array<std::span<const uint8_t>, 4> lists;
    size_t of_draw = 4;
    for (size_t i = 0; i < 4; ++i) {
        lists[i] = tables_.blob(from.lists[i]);
        if (from.lists[i] == kNoBone) of_draw = i;
    }
    if (of_draw < 4) lists[of_draw] = own;

    const ShaderData data = with_own(what.for_vertices, false);
    const ShaderCode& code = *what.vertices;
    const auto& inputs = tables_.programs[from.program].inputs;
    const size_t links = what.pixels ? what.links.size() : 0, width = 10 + links;
    std::vector<float> made(all * width);  // place, depth, uv, colour, then what the program for the pixels wants
    code.prepare(work_);
    for (size_t first = 0; first < all; first += kLanes) {
        const uint32_t count = uint32_t(std::min<size_t>(kLanes, all - first));
        for (const ShaderCode::Value& input : code.inputs) {
            const bool vertex = ShaderCode::find({&input, 1}, "SV_VertexID", 0), copy = ShaderCode::find({&input, 1}, "SV_InstanceID", 0);
            const auto found = std::ranges::find(inputs, input.index, &SzTables::Input::what);
            for (uint32_t i = 0; i < count; ++i) {
                const uint32_t number = what.numbers[(first + i) % each], instance = uint32_t((first + i) / each);
                std::array<uint32_t, 4> value{};
                if (vertex || copy) value.fill(vertex ? number : instance);
                else if (found != inputs.end() && found->list < 4) value = dxgi_value(lists[found->list], size_t(found->each ? instance : number) * from.strides[found->list] + found->place, found->format);
                for (uint32_t part = 0; part < 4; ++part)
                    if (input.mask >> part & 1) work_.in(input.place, part).at[i] = value[part];
            }
        }
        const uint32_t left = work_.steps;
        if (left < kStepsAtOnce) return;  // too much for one picture
        work_.steps = kStepsAtOnce;
        code.run(data, work_);
        work_.steps += left - kStepsAtOnce;
        for (uint32_t i = 0; i < count; ++i) {
            float* to = &made[(first + i) * width];
            const auto output = [&](int32_t place, uint32_t part) { return work_.out(uint32_t(place), part).number(i); };
            const float w = output(what.place, 3);
            const Vec at{output(what.place, 0) / w, output(what.place, 1) / w, output(what.place, 2) / w};
            std::ranges::copy(at, to);
            to[3] = dot(minus(at, camera.at), camera.forward) / (scale_ > 0 ? scale_ : 1);
            for (uint32_t part = 0; part < 2; ++part) to[4 + part] = what.uv < 0 ? 0 : output(what.uv, part);
            for (uint32_t part = 0; part < 4; ++part) to[6 + part] = what.colour < 0 ? 1 : std::max(output(what.colour, part), 0.f);
            // One that is nowhere is how programs leave out a particle.
            bool there = std::isfinite(to[3]) && std::fabs(to[4]) < 1e6f && std::fabs(to[5]) < 1e6f;
            for (size_t part = 6; part < 10; ++part)
                if (!(to[part] < 1e30f)) there = false;
            if (!there) to[0] = NAN;
            for (size_t link = 0; link < links; ++link)
                if (what.links[link].what == Template::From::kOutput) to[10 + link] = output(int32_t(what.links[link].from), what.links[link].from_part);
        }
    }

    std::vector<const float*> used;
    std::array<float, 4> top{}, area{INFINITY, INFINITY, -INFINITY, -INFINITY};
    for (size_t copy = 0; copy < now.copies; ++copy)
        for (size_t i = 0; i < what.order.size(); i += 3) {
            const float* corner[3];
            for (size_t n = 0; n < 3; ++n) corner[n] = &made[(copy * each + what.order[i + n]) * width];
            if (std::isnan(corner[0][0]) || std::isnan(corner[1][0]) || std::isnan(corner[2][0])) continue;
            const Vec a{corner[0][0], corner[0][1], corner[0][2]}, side = minus({corner[1][0], corner[1][1], corner[1][2]}, a), other = minus({corner[2][0], corner[2][1], corner[2][2]}, a), area_of = cross(side, other);
            if (!(dot(area_of, area_of) > 0)) continue;
            used.insert(used.end(), corner, corner + 3);
        }
    if (used.empty()) return;
    for (const float* corner : used) {
        for (size_t c = 0; c < 4; ++c) top[c] = std::max(top[c], corner[6 + c]);
        for (size_t c = 0; c < 2; ++c) area[c] = std::min(area[c], corner[4 + c]), area[2 + c] = std::max(area[2 + c], corner[4 + c]);
    }

    SzDraw draw;
    draw.blend = from.blend == 1;
    std::array<float, 4> colour{1, 1, 1, 1};
    bool inside = false;
    if (what.pixels) {
        // In steps, so that small changes do not need another picture.
        for (size_t c = 0; c < 4; ++c) colour[c] = top[c] > 1e-6f ? std::exp2(std::ceil(std::log2(top[c]) * 4 - 1e-3f) / 4) : 1;
        inside = area[2] - area[0] <= 2 && area[3] - area[1] <= 2;
        const bool whole = area[0] >= -1e-3f && area[1] >= -1e-3f && area[2] <= 1.001f && area[3] <= 1.001f && area[2] - area[0] >= 0.5f && area[3] - area[1] >= 0.5f;
        if (whole) area = {0, 0, 1, 1};
        if (!inside) area = {0.5f / kSide, 0.5f / kSide, 1 - 0.5f / kSide, 1 - 0.5f / kSide};

        // Each other input as the plane over the uv that fits the corners best: a + b * u + c * v.
        std::vector<std::array<float, 3>> planes(links);
        const auto mean = [&](auto value) {
            double sum = 0;
            for (const float* corner : used) sum += value(corner);
            return sum / double(used.size());
        };
        const double u = mean([](const float* c) { return c[4]; }), v = mean([](const float* c) { return c[5]; });
        const double uu = mean([&](const float* c) { return (c[4] - u) * (c[4] - u); }), uv = mean([&](const float* c) { return (c[4] - u) * (c[5] - v); }), vv = mean([&](const float* c) { return (c[5] - v) * (c[5] - v); });
        const double small = 1e-6 * (uu + vv) + 1e-12, under = (uu + small) * (vv + small) - uv * uv;
        for (size_t i = 0; i < links; ++i) {
            using From = Template::From;
            const From& link = what.links[i];
            if (link.what == From::kColour) planes[i] = {colour[link.part], 0, 0};
            if (link.what == From::kFront) planes[i] = {std::bit_cast<float>(~0u), 0, 0};
            if (link.what == From::kColour || link.what == From::kFront) continue;
            const size_t at = link.what == From::kPlace ? link.part : link.what == From::kDepth ? 3 : 10 + i;
            const double q = mean([&](const float* c) { return std::isfinite(c[at]) ? c[at] : 0; });
            const double qu = mean([&](const float* c) { return std::isfinite(c[at]) ? (c[at] - q) * (c[4] - u) : 0; }), qv = mean([&](const float* c) { return std::isfinite(c[at]) ? (c[at] - q) * (c[5] - v) : 0; });
            const double b = (qu * (vv + small) - qv * uv) / under, c = (qv * (uu + small) - qu * uv) / under;
            planes[i] = {float(q - b * u - c * v), float(b), float(c)};
        }

        uint64_t key = 0xcbf29ce484222325;
        const auto mix = [&](const void* data_at, size_t size) {
            for (size_t i = 0; i < size; ++i) key = (key ^ static_cast<const uint8_t*>(data_at)[i]) * 0x100000001b3;
        };
        mix(planes.data(), planes.size() * sizeof planes[0]), mix(colour.data(), sizeof colour), mix(area.data(), sizeof area);
        for (const uint32_t row : what.rows)
            if (row < numbers.size() / 4) mix(&numbers[row * 4], 16);
        if (std::ranges::contains(std::span(from.values).subspan(16), kThisDraw, &SzTables::List::blob)) mix(&now.blob, sizeof now.blob);

        if (what.turn != turn_) what.turn = turn_, what.used = 0;
        constexpr uint32_t kMost = 8;  // what comes after that shares the last one
        const uint32_t number = std::min(what.used++, kMost - 1);
        if (number >= what.baked.size()) what.baked.resize(number + 1);
        Baked& baked = what.baked[number];
        const bool first = baked.picture < 0, other = !first && baked.key != key;
        if (first && (!first_ || pictures_.size() >= kMostPictures)) return;  // one picture later
        if (other) stale_ += baked.steps;
        if (first || (other && again_ && turn_ - baked.turn >= wait_)) {
            baked.colour = colour, baked.area = area, baked.inside = inside, baked.key = key, baked.turn = turn_;
            try {
                bake(what, with_own(what.for_pixels, true), baked, planes);
                uint32_t& left = first ? first_ : again_;
                left -= std::min(left, baked.steps);
            } catch (const std::runtime_error& error) {
                refuse(error.what());
                what.pixels = nullptr;
            }
        }
        colour = baked.colour, area = baked.area, inside = baked.inside, draw.picture = baked.picture;
    }
    if (!what.pixels) {
        try {
            draw.picture = plain_picture(tables_.main_picture(from));
        } catch (const std::runtime_error& error) {
            refuse(error.what());
        }
        colour = {1, 1, 1, 1}, inside = false;
        if (from.blend == 2) return;
    }

    draw.corners.reserve(used.size());
    for (const float* corner : used) {
        EffectCorner& to = draw.corners.emplace_back(EffectCorner{{corner[0], corner[1], corner[2]}, {}, {corner[4], corner[5]}});
        for (size_t c = 0; c < 4; ++c) to.colour[c] = what.pixels && !what.coloured[c] ? 1 : std::clamp(corner[6 + c] / colour[c], 0.f, 1.f);
        for (size_t c = 0; c < 3; ++c) to.colour[c] = std::pow(to.colour[c] * (draw.blend ? to.colour[3] : 1), 1 / gamma_);
        if (from.blend == 1 || from.blend == 3 || from.blend == 5) to.colour[3] = 1;
        // From the middle of its first pixel to that of its last.
        for (size_t c = 0; inside && c < 2; ++c) {
            const float size = area[2 + c] - area[c];
            to.uv[c] = (0.5f + (kSide - 1) * (size > 0 ? std::clamp((corner[4 + c] - area[c]) / size, 0.f, 1.f) : 0)) / kSide;
        }
    }
    out.push_back(std::move(draw));
}

void SzEffect::bake(const Template& what, const ShaderData& data, Baked& to, std::span<const std::array<float, 3>> inputs) {
    const auto& area = to.area;
    const ShaderCode& code = *what.pixels;
    const auto* target = ShaderCode::find(code.outputs, "SV_Target", 0);
    if (!target) throw std::runtime_error("a program of it gives no colours");
    const uint8_t blend = tables_.draws[size_t(&what - templates_.data())].blend;
    Bytes pixels(kSide * kSide * 4);
    code.prepare(work_);
    const uint32_t steps = std::exchange(work_.steps, kSteps);
    for (uint32_t first = 0; first < kSide * kSide; first += kLanes) {
        for (size_t i = 0; i < inputs.size(); ++i)
            for (uint32_t lane = 0; lane < kLanes; ++lane) {
                const float u = area[0] + (area[2] - area[0]) * float((first + lane) % kSide) / (kSide - 1), v = area[1] + (area[3] - area[1]) * float((first + lane) / kSide) / (kSide - 1);
                work_.in(what.links[i].place, what.links[i].part).set(lane, what.links[i].what == Template::From::kFront ? inputs[i][0] : inputs[i][0] + inputs[i][1] * u + inputs[i][2] * v);
            }
        code.run(data, work_);
        for (uint32_t lane = 0; lane < kLanes; ++lane) {
            std::array<float, 4> light;
            for (uint32_t part = 0; part < 4; ++part) {
                light[part] = work_.out(target->place, part).number(lane);
                if (std::isnan(light[part])) light[part] = 0;
            }
            float alpha = std::clamp(light[3], 0.f, 1.f);
            if (blend == 3 || blend == 5 || blend == 1) alpha = 1;
            if (work_.dropped.at[lane]) light = {}, alpha = 0;
            std::array<float, 3> shown{};
            if (blend == 2) {  // what it leaves of the scene
                alpha = work_.dropped.at[lane] ? 0 : 1 - std::clamp(std::max({light[0], light[1], light[2]}), 0.f, 1.f);
            } else {
                const bool with_alpha = blend != 1 && blend != 3 && blend != 4 && blend != 5;
                for (size_t c = 0; c < 3; ++c) shown[c] = toned(light[c] * (with_alpha ? alpha : 1), exposure_, gamma_);
                // Light without alpha is added to the scene. A picture can do that only as far as it hides the scene.
                if (blend != 1) alpha = std::max({alpha, shown[0], shown[1], shown[2]});
                for (float& c : shown) c = alpha > 0 ? c / alpha : 0;
            }
            uint8_t* pixel = &pixels[(first + lane) * 4];
            for (size_t c = 0; c < 3; ++c) pixel[c] = uint8_t(shown[c] * 255 + 0.5f);
            pixel[3] = uint8_t(alpha * 255 + 0.5f);
        }
    }
    if (to.picture < 0) to.picture = int32_t(pictures_.size()), pictures_.push_back({{kSide, kSide, {}}, 0});
    Shown& shown = pictures_[size_t(to.picture)];
    if (shown.picture.pixels != pixels) shown.picture.pixels = std::move(pixels), ++shown.version;
    to.steps = kSteps - std::exchange(work_.steps, steps);
}

}  // namespace rb2::modloader
