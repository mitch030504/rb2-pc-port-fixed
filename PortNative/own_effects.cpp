#include "own_effects.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <random>
#include <tuple>

#include "little_reader.h"

namespace rb2::modloader {
namespace {

using Four = std::array<float, 4>;
constexpr float kDegree = std::numbers::pi_v<float> / 180;
constexpr float kNear = 1e-6f;  // squares of lengths up to this have no direction
constexpr Matrix kUnit{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
// The original has no limits for these; a file that needs more would only stop the game.
constexpr size_t kMostAlive = 0x2000, kMostQuads = 0x10000, kDeepest = 64;

[[noreturn]] void broken(const char* what) { throw std::runtime_error(what); }

// As they are in the file.
struct Part {
    uint32_t root, roots;
    float scale[2], position[3], turn_from[3], turn_to[3];
    int32_t stop;  // below 0: never
    uint32_t flags;
};
enum PartFlags : uint32_t { kFollowsPlace = 1, kFollowsTurn = 2, kFollowsAlive = 4, kEndsSoftly = 8 };
struct Node {
    enum Type : uint8_t { kEmpty, kEmitter, kParticle } type;
    enum Kind : uint8_t { kQuad, kShape, kCone } kind;
    enum Emitter : uint8_t { kCircle = 1, kRectangle, kPoint } emitter;  // else a sphere
    enum Facing : uint8_t { kCamera, kOutwards, kOwn } facing;
    uint32_t flags, more_flags;
    int32_t delay, delay_random, most, life, life_random, period, period_random, burst, burst_random;
    uint32_t child, children, position, turn;
    float position_random[3], turn_random[3];
    uint8_t edge, unused[3];
    uint32_t emitter_curves[5];  // distance, speed, two sizes, angle
    float emitter_random[5], ordered_step;
    uint8_t along_velocity, texture;
    int8_t blend;
    uint8_t animated;
    float towards_camera, start_turn, start_turn_random, spin_random;
    uint32_t spin;
    float axis[3];
    uint32_t colours[2], alphas[2], size, sides;
    float colour_random[4], size_random, sides_random[2];
    uint8_t texture_mode, frame_mode, edges[2];
    float scroll[2];
    uint32_t frame, frames, shape, shapes;
    int32_t cone_life, cone_life_random, cone_step, cone_swapped;
    uint32_t cone, cones, modifier, modifiers;
    float glare[3];
};
static_assert(sizeof(Part) == 0x3c && sizeof(Node) == 0x128 && offsetof(Node, colours) == 0xac && offsetof(Node, glare) == 0x11c);
enum NodeFlags : uint32_t { kRepeats = 1, kNoSpin = 2, kOwnSides = 4, kSecondColour = 8, kHidden = 0x10 };
enum MoreFlags : uint32_t { kAlongStrip = 1, kFlatStrip = 2, kOrdered = 4, kRandomAxis = 8 };
struct Curve {
    uint32_t key;
    uint16_t keys;
    uint8_t animated, smooth;
    Four constant;
};
struct Key {
    float time;
    Four value;
};
struct Point { float x, y; };
struct ConePoint { float outer, inner, up, along; };
struct Frame { float duration, offset[2], step[2]; };
struct Modifier { uint32_t type, direction, strength; };

struct Bone {
    int32_t parent;
    Vec place, turn, scale;  // the turn in degrees
};
struct ModelVertex { float at[3], normal[3], colour[4], uv[2]; };
struct Mesh {
    uint32_t bone, material;
    int32_t image;
    std::vector<ModelVertex> vertices;
    std::vector<uint32_t> indices;
};
struct TrackKey {
    float time, value, control;
    uint32_t type;
};
struct Track {
    uint8_t target, property, component, unused;
    uint32_t index;
};
struct KeyedTrack : Track { std::vector<TrackKey> keys; };
struct Model {
    std::vector<Bone> bones;
    std::vector<Mesh> meshes;
    float end;
    std::vector<KeyedTrack> tracks;
};
struct ModelMaterial {
    uint8_t blend;
    bool one_sided, tinted = false, scrolls = false;
    Four tint{}, scroll{};
};
struct ModelPart {
    const Model* model = nullptr;
    bool repeats = false;
    float from = 0, to = 0, speed = 1;
};

template <typename T>
T record(LittleReader& from, std::initializer_list<std::pair<size_t, size_t>> numbers) {
    const uint8_t* const bytes = from.bytes(sizeof(T));
    for (const auto& [first, count] : numbers)
        for (size_t i = 0; i < count; ++i) {
            float number;
            std::memcpy(&number, bytes + first + i * 4, 4);
            if (!std::isfinite(number)) broken("it has a number that is none");
        }
    T out;
    std::memcpy(&out, bytes, sizeof out);
    return out;
}

template <typename T>
std::vector<T> table(LittleReader& from, uint32_t count, std::initializer_list<std::pair<size_t, size_t>> numbers) {
    if (count > from.left() / sizeof(T)) broken("it ends too early");
    std::vector<T> out;
    out.reserve(count);
    while (out.size() < count) out.push_back(record<T>(from, numbers));
    return out;
}

bool within(uint32_t first, uint32_t count, size_t size) { return first <= size && count <= size - first; }

template <size_t N>
std::array<float, N> numbers(LittleReader& from) {
    std::array<float, N> out;
    for (float& number : out) number = from.number();
    return out;
}

EffectImage image(LittleReader& from) {
    const uint32_t width = from.take<uint32_t>(), height = from.take<uint32_t>();
    const uint64_t size = uint64_t(width) * height;
    if (!size || size > 0x1000000) broken("it has a picture of a size that cannot be");
    const uint8_t* const pixels = from.bytes(size_t(size) * 4);
    return {28, width, height, Bytes(pixels, pixels + size * 4)};
}

Vec degrees(const Four& q) {
    const auto [x, y, z, w] = q;
    const float s = 2 * (w * y - z * x);
    return {std::atan2(2 * (w * x + y * z), 1 - 2 * (x * x + y * y)) / kDegree, std::abs(s) >= 1 ? std::copysign(90.f, s) : std::asin(s) / kDegree,
            std::atan2(2 * (w * z + x * y), 1 - 2 * (y * y + z * z)) / kDegree};
}

Matrix scaled(float x, float y, float z) { return {x, 0, 0, 0, 0, y, 0, 0, 0, 0, z, 0, 0, 0, 0, 1}; }
Matrix scaled(float by) { return scaled(by, by, by); }
Matrix shifted(const Vec& by) { return {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, by[0], by[1], by[2], 1}; }
Matrix of_rows(const Vec& x, const Vec& y, const Vec& z) { return {x[0], x[1], x[2], 0, y[0], y[1], y[2], 0, z[0], z[1], z[2], 0, 0, 0, 0, 1}; }
Vec row(const Matrix& m, size_t i) { return {m[i * 4], m[i * 4 + 1], m[i * 4 + 2]}; }
Vec cross(const Vec& a, const Vec& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
float dot(const Vec& a, const Vec& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vec minus(const Vec& a, const Vec& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Vec direction(const Vec& v, const Vec& without) {
    const float square = dot(v, v);
    if (!(square > kNear) || !std::isfinite(square)) return without;
    const float by = 1 / std::sqrt(square);
    return {v[0] * by, v[1] * by, v[2] * by};
}
Matrix lengths(const Matrix& m) {
    const auto length = [&](size_t i) { return std::sqrt(dot(row(m, i), row(m, i))); };
    return scaled(length(0), length(1), length(2));
}

// In radians; around z first, then x, then y.
Matrix turned(float x, float y, float z) {
    const float sx = std::sin(x), cx = std::cos(x), sy = std::sin(y), cy = std::cos(y), sz = std::sin(z), cz = std::cos(z);
    return {cz * cy + sz * sx * sy, sz * cx, sz * sx * cy - cz * sy, 0, cz * sx * sy - sz * cy, cz * cx, sz * sy + cz * sx * cy, 0, cx * sy, -sx, cx * cy, 0, 0, 0, 0, 1};
}
Matrix turned(const Vec& degrees) { return turned(degrees[0] * kDegree, degrees[1] * kDegree, degrees[2] * kDegree); }
// An axis that is not of length 1 is taken as it is, as in the original.
Matrix turned_around(const Vec& a, float angle) {
    const float s = std::sin(angle), c = std::cos(angle);
    const auto [x, y, z] = a;
    return {(1 - x * x) * c + x * x, x * y * (1 - c) + z * s, x * z * (1 - c) - y * s, 0, x * y * (1 - c) - z * s, (1 - y * y) * c + y * y, y * z * (1 - c) + x * s, 0,
            x * z * (1 - c) + y * s, y * z * (1 - c) - x * s, (1 - z * z) * c + z * z, 0, 0, 0, 0, 1};
}

// The original's std::uniform_int_distribution and its own way to make a float.
uint32_t whole(std::mt19937& random, uint32_t most) {
    if (most == ~0u) return uint32_t(random());
    const uint32_t count = most + 1;
    uint64_t product = uint64_t(random()) * count;
    if (uint32_t(product) <= most)
        while (uint32_t(product) < ~most % count) product = uint64_t(random()) * count;
    return uint32_t(product >> 32);
}
int32_t whole(std::mt19937& random, int32_t base, int32_t range) {
    const uint32_t low = range < 0 ? uint32_t(range) : 0;
    return int32_t(uint32_t(base) + low + whole(random, range < 0 ? 0 - low : uint32_t(range)));
}
float part(std::mt19937& random) { return float(uint32_t(random()) >> 8) * 0x1p-24f; }

}  // namespace

struct OwnEffect::File {
    uint32_t number;
    float size, glare, glare_size;
    std::vector<Part> parts;
    std::vector<Node> nodes;
    std::vector<Curve> curves;
    std::vector<Key> keys;
    std::vector<Point> shapes;
    std::vector<ConePoint> cones;
    std::vector<Frame> frames;
    std::vector<Modifier> modifiers;
    std::vector<EffectImage> images;
    std::array<int32_t, 256> textures;  // which of the images
    std::vector<ModelMaterial> materials;
    std::vector<Model> models;
    std::vector<ModelPart> model_parts;  // one for each part, without a model for those with particles

    explicit File(LittleReader from) {
        if (from.take<uint32_t>() != 0x46325658) broken("it is not an .xv2fx file");
        const uint32_t version = from.take<uint32_t>();
        if (version != 3 && version != 4) broken("it is of an unknown version");
        number = from.take<uint32_t>();
        const auto counts = from.take<std::array<uint32_t, 8>>();
        if (std::ranges::max(counts) > 0x100000) broken("it says that it has more parts of a kind than can be");
        const auto settings = ::rb2::modloader::numbers<12>(from);
        size = settings[0], glare = settings[4], glare_size = settings[5];
        if (!inverse(scaled(size))) broken("its size is 0");
        parts = table<Part>(from, counts[0], {{8, 11}});
        nodes = table<Node>(from, counts[1], {{0x40, 6}, {0x70, 6}, {0x8c, 4}, {0xa0, 3}, {0xc4, 7}, {0xe4, 2}, {0x11c, 3}});
        curves = table<Curve>(from, counts[2], {{8, 4}});
        keys = table<Key>(from, counts[3], {{0, 5}});
        shapes = table<Point>(from, counts[4], {{0, 2}});
        cones = table<ConePoint>(from, counts[5], {{0, 4}});
        frames = table<Frame>(from, counts[6], {{0, 5}});
        modifiers = table<Modifier>(from, counts[7], {});
        check();
        textures.fill(-1);
        for (uint32_t left = std::min(from.take<uint32_t>(), 256u); left; --left) {
            const uint32_t slot = from.take<uint32_t>();
            if (slot >= textures.size()) broken("it has a picture for a place that is not there");
            textures[slot] = int32_t(images.size());
            images.push_back(image(from));
        }
        model_parts.resize(parts.size());
        if (version == 4) read_models(from);
    }

    void check() const {
        const auto curve = [&](std::initializer_list<uint32_t> indices) {
            for (const uint32_t index : indices)
                if (index >= curves.size()) broken("it uses a curve that is not there");
        };
        for (const Curve& c : curves)
            if (c.animated && !within(c.key, c.keys, keys.size())) broken("it uses keys that are not there");
        for (const Part& p : parts)
            if (!within(p.root, p.roots, nodes.size())) broken("it uses nodes that are not there");
        for (const Modifier& m : modifiers) curve({m.direction, m.strength});
        std::vector<uint32_t> parents(nodes.size());
        size_t links = 0;
        for (const Node& n : nodes) {
            if (!within(n.child, n.children, nodes.size())) broken("it uses nodes that are not there");
            if (!within(n.frame, n.frames, frames.size()) || !within(n.shape, n.shapes, shapes.size()) || !within(n.cone, n.cones, cones.size()) ||
                !within(n.modifier, n.modifiers, modifiers.size()))
                broken("a node of it uses points that are not there");
            curve({n.position, n.turn, n.spin, n.colours[0], n.colours[1], n.alphas[0], n.alphas[1], n.size, n.sides});
            for (const uint32_t index : n.emitter_curves) curve({index});
            if ((links += n.children) > 0x100000) broken("its nodes have too many children");
            for (uint32_t i = 0; i < n.children; ++i) ++parents[n.child + i];
        }
        // A node below itself would never end. The original does not look for that.
        std::vector<uint32_t> level, next;
        for (uint32_t i = 0; i < nodes.size(); ++i)
            if (!parents[i]) level.push_back(i);
        size_t seen = 0, depth = 0;
        for (; !level.empty() && depth < kDeepest; ++depth, level.swap(next), next.clear()) {
            seen += level.size();
            for (const uint32_t at : level)
                for (uint32_t i = 0; i < nodes[at].children; ++i)
                    if (!--parents[nodes[at].child + i]) next.push_back(nodes[at].child + i);
        }
        if (seen != nodes.size()) broken("its nodes are in a circle or too deep");
    }

    void read_models(LittleReader& from) {
        const uint32_t programs = from.count(0x100, 8);
        for (uint32_t i = 0; i < programs * 2; ++i) from.bytes(from.take<uint32_t>());
        for (uint32_t left = from.count(0x1000, 12); left; --left) {
            if (from.take<uint32_t>() >= programs) broken("a material of it has a shader that is not there");
            ModelMaterial& material = materials.emplace_back();
            material.blend = from.take<uint8_t>();
            material.one_sided = from.take<uint8_t>() == 1;
            from.take<uint16_t>();
            for (uint32_t uniforms = from.count(0x400, 17); uniforms; --uniforms) {
                const std::string name = from.text(from.take<uint8_t>());
                const Four value = ::rb2::modloader::numbers<4>(from);
                if (name == "g_MaterialCol0_VS" || name == "g_MaterialCol0_PS") material.tinted = true, material.tint = value;
                if (name == "g_TexScroll0_VS" || name == "g_TexScroll0_PS") material.scrolls = true, material.scroll = value;
            }
        }
        const size_t first_image = images.size();
        for (uint32_t left = from.count(0x400, 12); left; --left) images.push_back(image(from));
        for (uint32_t left = from.count(0x400, 20); left; --left) models.push_back(read_model(from, first_image));
        for (uint32_t left = from.count(0x100000, 24); left; --left) {
            const uint32_t at = from.take<uint32_t>(), model = from.take<uint32_t>();
            if (at >= parts.size() || model >= models.size()) broken("it uses a model that is not there");
            ModelPart& to = model_parts[at];
            to.model = &models[model];
            to.repeats = (from.take<uint32_t>() & 0xff) == 1;
            to.from = from.number(), to.to = from.number(), to.speed = from.number();
            if (to.speed <= 0) to.speed = 1;
        }
    }

    Model read_model(LittleReader& from, size_t first_image) const {
        Model model;
        for (uint32_t left = from.count(0x1000, 44); left; --left) {
            Bone& bone = model.bones.emplace_back();
            bone.parent = from.take<int32_t>();
            bone.place = ::rb2::modloader::numbers<3>(from), bone.turn = degrees(::rb2::modloader::numbers<4>(from)), bone.scale = ::rb2::modloader::numbers<3>(from);
        }
        for (uint32_t left = from.count(0x1000, 28); left; --left) {
            Mesh& mesh = model.meshes.emplace_back();
            mesh.bone = from.take<uint32_t>(), mesh.material = from.take<uint32_t>(), mesh.image = from.take<int32_t>();
            if (mesh.bone >= model.bones.size() || mesh.material >= materials.size() || (mesh.image >= 0 && size_t(mesh.image) >= images.size() - first_image))
                broken("a mesh of it uses something that is not there");
            mesh.image = mesh.image < 0 ? -1 : int32_t(first_image) + mesh.image;
            from.bytes(8);
            mesh.vertices.resize(from.count(0x100000, sizeof(ModelVertex)));
            for (ModelVertex& vertex : mesh.vertices) vertex = from.take<ModelVertex>();
            mesh.indices.resize(from.count(0x100000, 4));
            for (uint32_t& index : mesh.indices)
                if ((index = from.take<uint32_t>()) >= mesh.vertices.size()) broken("a mesh of it uses a vertex that is not there");
        }
        const uint32_t first = from.take<uint32_t>();
        model.end = float(std::max(first, from.take<uint32_t>()));
        for (uint32_t left = from.count(0x100000, 12); left; --left) {
            KeyedTrack& track = model.tracks.emplace_back(KeyedTrack{from.take<Track>(), {}});
            if (track.component > 3 || track.index >= (track.target ? materials.size() : model.bones.size())) broken("a track of it moves something that is not there");
            track.keys = table<TrackKey>(from, from.count(0x10000, sizeof(TrackKey)), {{0, 3}});
        }
        return model;
    }

    Four at(uint32_t index, float time) const {
        const Curve& curve = curves[index];
        if (!curve.animated || !curve.keys) return curve.constant;
        const Key *before = nullptr, *after = nullptr;
        for (const Key& key : std::span(keys).subspan(curve.key, curve.keys)) {
            if (key.time == time) return key.value;
            if (key.time < time ? !before || key.time > before->time : !after || key.time < after->time) (key.time < time ? before : after) = &key;
        }
        if (!before) return after->value;
        if (!after || !curve.smooth) return before->value;
        const float by = (time - before->time) / (after->time - before->time);
        Four out;
        for (size_t i = 0; i < 4; ++i) out[i] = (after->value[i] - before->value[i]) * by + before->value[i];
        return out;
    }
    Vec three(uint32_t index, float time) const {
        const Four value = at(index, time);
        return {value[0], value[1], value[2]};
    }
};

OwnEffect::OwnEffect(std::span<const uint8_t> file) : file_(std::make_shared<const File>(LittleReader(file))) {}
uint32_t OwnEffect::number() const { return file_->number; }
size_t OwnEffect::parts() const { return file_->parts.size(); }
std::span<const EffectImage> OwnEffect::images() const { return file_->images; }

struct OwnEffectRun::State {
    using File = OwnEffect::File;
    // A node that lives.
    struct Item {
        const Node* node;
        uint32_t index;
        enum { kWaits, kLives, kEnds, kGone } state = kWaits;
        float age = 0, time = 0;
        int32_t delay, life, period, cone_life = 0;
        bool repeats, flipped = false;
        Vec position_random, turn_random, velocity, axis_random{};
        Matrix rotation = kUnit, travelled = kUnit, spawn, attached, raised = kUnit, world = kUnit;
        std::vector<std::unique_ptr<Item>> children;
        float countdown = 0, size_1 = 0, size_2 = 0, ordered = 0;
        Four colour_random{};
        float size_random = 0, sides_random[2]{}, spin_random = 0, turn = 0;
        float size = .5f, sides[2]{.5f, .5f};
        Four colours[2]{{1, 1, 1, 1}, {1, 1, 1, 1}};
        float frame_age = 0, offset[2]{}, extent[2]{1, 1};
        uint32_t frame = 0;
    };
    struct Quad {
        std::tuple<int32_t, uint8_t, int32_t, Vec> order;
        std::array<EffectCorner, 4> corners;
    };
    struct Eye {
        Matrix camera;  // from the camera to the space of the effect
        std::vector<Quad> quads;
        size_t tried = 0;
    };

    std::shared_ptr<const File> file;
    const Part& part;
    const ModelPart& model;
    std::mt19937 random;
    Matrix to_game, from_game, start = kUnit, place = kUnit, attached = kUnit;
    float scale, age = 0, played = 0;
    bool started = false, ending = false;
    size_t alive = 0;
    std::vector<std::unique_ptr<Item>> roots;

    State(std::shared_ptr<const File> from, uint32_t index, uint32_t seed)
        : file(std::move(from)), part(file->parts.at(index)), model(file->model_parts[index]), random(seed), to_game(scaled(-file->size, file->size, -file->size)), from_game(*inverse(to_game)) {
        scale = (part.scale[1] - part.scale[0]) * modloader::part(random) + part.scale[0];
        Vec turn;
        for (size_t i = 0; i < 3; ++i) turn[i] = (part.turn_to[i] - part.turn_from[i]) * modloader::part(random) + part.turn_from[i];
        start = turned(turn);
    }

    void put(const Matrix& placement) {
        Matrix now = times(times(to_game, placement), from_game);
        if (started) {
            if (!(part.flags & kFollowsTurn)) std::copy_n(place.begin(), 12, now.begin());
            if (!(part.flags & kFollowsPlace)) std::copy_n(place.begin() + 12, 4, now.begin() + 12);
        }
        place = now;
        attached = times(times(start, shifted({part.position[0], part.position[1], part.position[2]})), place);
    }

    std::unique_ptr<Item> make(uint32_t index, const Matrix& spawn, const Vec& velocity) {
        const Node& n = file->nodes[index];
        auto item = std::make_unique<Item>();
        Item& to = *item;
        ++alive;
        to.node = &n, to.index = index, to.spawn = spawn, to.velocity = velocity, to.attached = attached;
        // The order of these is what makes the same effect of the same seed.
        to.delay = whole(random, n.delay, n.delay_random);
        to.life = whole(random, n.life, n.life_random);
        whole(random, n.burst, n.burst_random);  // the original does nothing with it either
        to.period = whole(random, n.period, n.period_random);
        to.repeats = n.flags & kRepeats;
        for (size_t i = 0; i < 3; ++i) to.position_random[i] = n.position_random[i] * modloader::part(random), to.turn_random[i] = n.turn_random[i] * modloader::part(random);
        if (n.type == Node::kEmitter) {
            to.size_1 = n.emitter_random[2] * modloader::part(random);
            to.size_2 = n.emitter_random[3] * modloader::part(random);
        } else if (n.type == Node::kParticle) {
            for (size_t i = 0; i < 4; ++i) to.colour_random[i] = n.colour_random[i] * modloader::part(random);
            const float sizes = modloader::part(random);
            to.size_random = n.size_random * sizes, to.sides_random[0] = n.sides_random[0] * sizes, to.sides_random[1] = n.sides_random[1] * sizes;
            to.turn = n.start_turn_random * modloader::part(random) + n.start_turn;
            to.spin_random = n.spin_random * modloader::part(random);
            if (n.more_flags & kOrdered) to.flipped = random() >> 31;
            if (n.more_flags & kRandomAxis)
                for (float& number : to.axis_random) number = modloader::part(random);
            if (n.kind == Node::kCone && (to.cone_life = whole(random, n.cone_life, n.cone_life_random)) < 1) to.cone_life = to.life;
        }
        return item;
    }

    // Where the next child of an emitter starts.
    Matrix from_emitter(Item& item) {
        const Node& n = *item.node;
        const auto curve = [&](size_t i) { return file->at(n.emitter_curves[i], item.time)[0]; };
        const auto part = [&] { return modloader::part(random); };
        constexpr float kRound = 2 * std::numbers::pi_v<float>;
        const bool ordered = n.more_flags & kOrdered;
        const auto next = [&] { if ((item.ordered += n.ordered_step) > 1) item.ordered -= 1; };
        const auto tilted = [](float x, float z, float angle, float distance, bool moves) {
            Matrix out = times(shifted({0, distance, 0}), turned_around(direction({-z, 0, x}, {1, 0, 0}), -angle * kDegree));
            if (moves) out[12] += x, out[14] += z;
            return out;
        };
        if (n.emitter == Node::kPoint) {
            const float distance = curve(2) + item.size_1, around = part() * kRound, r = part() * 1e-5f;
            return tilted(std::cos(around) * r, std::sin(around) * r, part() * 360, distance, true);
        }
        const float size = n.emitter == Node::kCircle || n.emitter == Node::kRectangle ? curve(2) + item.size_1 : 0;
        const float other = n.emitter == Node::kRectangle ? curve(3) + item.size_2 : 0;
        const float angle = curve(4) + part() * n.emitter_random[4], distance = curve(0) + part() * n.emitter_random[0];
        float x = 0, z = 0;
        if (n.emitter == Node::kCircle) {
            if (ordered && n.edge == 1) {
                x = size * std::cos(item.ordered * kRound), z = size * std::sin(item.ordered * kRound);
                next();
            } else {
                const float r = part() * size, around = part() * kRound;
                x = r * std::cos(around), z = r * std::sin(around);
            }
            if (n.edge == 1) {
                const Vec at = direction({x, 0, z}, {1, 0, 0});
                x = at[0] * size, z = at[2] * size;
            }
        } else if (n.emitter == Node::kRectangle) {
            const auto across = [&](float half) { return part() * (half + half) - half; };
            if (!n.edge) {
                x = across(size), z = across(other);
            } else if (!ordered) {
                switch (whole(random, 2u)) {
                    case 0: x = -size, z = across(other); break;
                    case 1: x = size, z = across(other); break;
                    default: x = across(size), z = -other;
                }
            } else {
                const float at = item.ordered * 4;
                if (at > -1 && at < 1) x = -size, z = other - 2 * other * at;
                else if (at >= 1 && at < 2) x = 2 * size * (at - 1) - size, z = -other;
                else if (at >= 2 && at < 3) x = size, z = 2 * other * (at - 2) - other;
                else if (at >= 3 && at < 4) x = size - 2 * size * (at - 3), z = other;
                next();
            }
        } else {
            const float u = part(), r = part(), around = part() * kRound;
            return tilted(std::cos(around) * r, std::sin(around) * r, angle > 0 ? (angle - 5) * u + 5 : angle + (-5 - angle) * u, distance, false);
        }
        return tilted(x, z, angle, distance, true);
    }

    void emit(Item& item) {
        const Node& n = *item.node;
        for (uint32_t i = 0; i < n.children; ++i) {
            const uint32_t index = n.child + i;
            const int32_t most = file->nodes[index].most;
            auto living = std::ranges::count(item.children, index, [](const auto& child) { return child->index; });
            for (int32_t left = n.burst; left > 0 && (most <= 0 || living < most) && alive < kMostAlive; --left, ++living) {
                Matrix from = times(item.rotation, item.world);
                Vec velocity = n.type == Node::kParticle ? item.velocity : Vec{};
                if (n.type == Node::kEmitter) {
                    from = times(from_emitter(item), from);
                    velocity[1] = file->at(n.emitter_curves[1], item.time)[0] + n.emitter_random[1] * modloader::part(random);
                }
                item.children.push_back(make(index, from, velocity));
            }
        }
    }

    void move(Item& item) {
        const Node& n = *item.node;
        if (item.state == Item::kWaits && item.age >= float(item.delay)) {
            item.state = Item::kLives, item.age = 0;
            if (n.type == Node::kEmpty && !item.repeats) emit(item);
        }
        if (ending && item.repeats) {
            item.state = Item::kEnds, item.repeats = false;
            if (n.type == Node::kParticle) emit(item);
            return;
        }
        if (item.state != Item::kLives) return;
        if (item.age >= float(item.life)) {
            if (!item.repeats) {
                item.state = Item::kEnds;
                if (n.type != Node::kEmitter) emit(item);
                return;
            }
            item.age = 0;
        }
        item.time = item.life < 1 ? 0 : item.age / float(item.life);
        for (const Modifier& m : std::span(file->modifiers).subspan(n.modifier, n.modifiers)) {
            if (m.type) continue;
            const Four towards = file->at(m.direction, item.time);
            const float by = file->at(m.strength, item.time)[0];
            for (size_t i = 0; i < 3; ++i) item.velocity[i] += towards[i] / 60 * by;
        }
        item.travelled = times(item.travelled, shifted({item.velocity[0] / 60, item.velocity[1] / 60, item.velocity[2] / 60}));
        Vec at = file->three(n.position, item.time), turn = file->three(n.turn, item.time);
        for (size_t i = 0; i < 3; ++i) at[i] += item.position_random[i], turn[i] += item.turn_random[i];
        item.world = times(times(times(item.travelled, item.raised), item.spawn), shifted(at));
        item.rotation = turned(turn);
    }

    void animate(Item& item) {
        const Node& n = *item.node;
        if (n.texture_mode == 1) {
            for (size_t i = 0; i < 2; ++i) item.offset[i] += n.scroll[i], item.extent[i] = 1;
            return;
        }
        if (!n.frames) {
            for (size_t i = 0; i < 2; ++i) item.offset[i] = 0, item.extent[i] = 1;
        } else {
            const Frame* const frames = &file->frames[n.frame];
            if (n.texture_mode == 2 && item.frame_age > frames[item.frame].duration) {
                if (n.frame_mode == 2) item.frame = item.frame + 1 < n.frames ? item.frame + 1 : 0;
                else if (n.frame_mode == 1) item.frame = whole(random, std::max(n.frames, 2u) - 2);  // never the last one, as in the original
                else item.frame += item.frame + 1 < n.frames;
                item.frame_age = 0;
            }
            if (item.frame >= n.frames) item.frame = 0;
            for (size_t i = 0; i < 2; ++i) item.offset[i] = frames[item.frame].offset[i], item.extent[i] = frames[item.frame].step[i];
        }
        item.frame_age += 1;
    }

    void paint(Item& item) {
        const Node& n = *item.node;
        if (!(n.flags & kNoSpin)) item.turn += file->at(n.spin, item.time)[0] + item.spin_random;
        item.size = item.sides[0] = item.sides[1] = file->at(n.size, item.time)[0] + item.size_random;
        if (n.flags & kOwnSides) {
            const Four sides = file->at(n.sides, item.time);
            for (size_t i = 0; i < 2; ++i) item.sides[i] = sides[i] + item.sides_random[i];
        }
        for (size_t c = 0; c < (n.flags & kSecondColour ? 2 : 1); ++c) {
            item.colours[c] = file->at(n.colours[c], item.time);
            item.colours[c][3] = file->at(n.alphas[c], item.time)[0];
            for (size_t i = 0; i < 4; ++i) item.colours[c][i] = std::clamp(item.colours[c][i] + item.colour_random[i], 0.f, 1.f);
        }
    }

    void play(std::vector<std::unique_ptr<Item>>& items) {
        for (size_t i = items.size(); i--;) {
            Item& item = *items[i];
            const Node& n = *item.node;
            if (n.type == Node::kParticle) {
                if (n.animated == 1) animate(item);
                if (n.kind == Node::kQuad) item.raised = shifted({0, n.along_velocity == 1 && n.facing == Node::kCamera ? (item.sides[1] + item.sides_random[1]) / 2 : 0, 0});
            }
            move(item);
            if (item.state == Item::kLives && n.type == Node::kParticle) paint(item);
            if (item.state == Item::kLives && n.type == Node::kEmitter) {
                if (item.countdown <= 0) {
                    emit(item);
                    item.countdown = float(item.period);
                } else {
                    item.countdown -= 1;
                }
            }
            play(item.children);
            item.age += 1;
            if (item.state == Item::kEnds && item.children.empty()) items.erase(items.begin() + ptrdiff_t(i)), --alive;
        }
    }

    void step(float to, const Matrix& placement) {
        put(placement);
        age = to;
        if (model.model) {
            started = true;
            return;
        }
        for (int left = 600; left && played + 1 <= to + .001f; --left, ++played) {
            if (!started)
                for (uint32_t i = 0; i < part.roots && alive < kMostAlive; ++i) roots.push_back(make(part.root + i, kUnit, {}));
            started = true;
            if (part.stop >= 0 && played >= float(part.stop)) {
                if (part.flags & kEndsSoftly) ending = true;
                else roots.clear(), alive = 0;
            }
            play(roots);
        }
    }

    const Matrix& attached_to(const Item& item) const { return part.flags & kFollowsAlive ? attached : item.attached; }

    // As it is turned itself, around its own axis.
    Matrix by_axis(const Item& item) const {
        const Node& n = *item.node;
        const float turn = item.flipped ? -item.turn : item.turn;
        const Vec axis{n.axis[0], n.axis[1], n.axis[2]}, &more = item.axis_random;
        Matrix out = item.rotation;
        // The original takes these degrees for radians.
        if (n.more_flags & kRandomAxis) out = times(turned((axis[0] + more[0]) * turn, (axis[1] + more[1]) * turn, (axis[2] + more[2]) * turn), out);
        else if (dot(axis, axis) >= kNear) out = times(turned_around(axis, turn * kDegree), out);
        return times(times(times(times(out, shifted(row(item.world, 3))), lengths(item.world)), scaled(scale)), attached_to(item));
    }
    Matrix upright(const Item& item) const {
        const Matrix at = times(item.world, attached_to(item));
        return times(times(turned({0, item.flipped ? -item.turn : item.turn, 0}), times(lengths(item.world), scaled(scale))), shifted(row(at, 3)));
    }
    Matrix as_it_is(const Item& item) const { return times(times(times(item.rotation, item.world), scaled(scale)), attached_to(item)); }

    static Matrix nearer(Matrix m, const Item& item, const Eye& eye) {
        const Vec by = direction(minus(row(eye.camera, 3), row(m, 3)), {});
        for (size_t i = 0; i < 3; ++i) m[12 + i] += by[i] * item.node->towards_camera;
        return m;
    }

    // Turned to where the node looks. False when it is not to be seen.
    bool facing(const Item& item, const Eye& eye, Matrix& out) const {
        const Node& n = *item.node;
        const Matrix& to = attached_to(item);
        const Vec at = moved(moved(row(item.world, 3), scaled(scale), 1), to, 1);
        const Matrix spin = turned({0, 0, item.flipped ? -item.turn : item.turn});
        if (n.facing == Node::kOutwards) {
            const Vec away = direction(minus(at, row(to, 3)), {}), side = direction(cross({0, 1, 0}, away), {1, 0, 0});
            out = times(spin, of_rows(side, cross(away, side), away));
        } else if (n.facing != Node::kCamera) {
            out = nearer(by_axis(item), item, eye);
            return true;
        } else if (n.along_velocity == 1) {
            if (item.velocity == Vec{}) return false;
            const Matrix world = times(item.world, to);
            const Vec up = direction(row(world, 1), {0, 1, 0});
            Vec away = direction(minus(row(world, 3), row(eye.camera, 3)), {0, 1, 0});
            if (std::abs(dot(up, away)) > .99825466f) away = {};
            const Vec side = direction(cross(up, away), {1, 0, 0}), front = direction(cross(side, up), {0, 0, 1});
            out = of_rows({-side[0], -side[1], -side[2]}, up, {-front[0], -front[1], -front[2]});
        } else {
            Matrix camera = eye.camera;
            camera[12] = camera[13] = camera[14] = 0;
            out = times(Matrix{-spin[0], -spin[1], 0, 0, spin[4], spin[5], 0, 0, 0, 0, -1, 0, 0, 0, 0, 1}, camera);
        }
        out = nearer(times(times(out, scaled(scale)), shifted(at)), item, eye);
        return true;
    }

    // Pictures are repeated and mirrored by cutting at their borders, so that every piece shows one picture and the edges can be clamped. Of a very
    // long piece the original cuts no more than this.
    static std::vector<float> cuts(float from, float to, uint8_t edges) {
        std::vector<float> out{0};
        const float low = std::min(from, to), high = std::max(from, to);
        if (edges != 2 && std::isfinite(high - low))
            for (float at = std::floor(low) + 1; at < high && out.size() < 9; at += 1) out.push_back((at - from) / (to - from));
        out.push_back(1);
        std::ranges::sort(out);
        return out;
    }

    void pieces(Eye& eye, const Item& item, const std::array<Vec, 4>& at, const std::array<Four, 4>& colours, const std::array<float, 4>& uv, bool glare) const {
        const Node& n = *item.node;
        const auto across = cuts(uv[0], uv[1], n.edges[0]), down = cuts(uv[2], uv[3], n.edges[1]);
        const int32_t blend = glare ? 1 : n.blend == -2 ? 2 : n.blend;
        const auto mixed = [](const auto& from, size_t i, float s, float t) {
            const float top = (from[1][i] - from[0][i]) * s + from[0][i];
            return ((from[3][i] - from[2][i]) * s + from[2][i] - top) * t + top;
        };
        const auto on_picture = [](float value, float middle, uint8_t edges) {
            if (edges == 2) return std::clamp(value, 0.f, 1.f);
            const float tile = std::floor(middle);
            return edges == 1 && std::fmod(tile, 2.f) != 0 ? 1 - (value - tile) : value - tile;
        };
        for (size_t u = 0; u + 1 < across.size(); ++u)
            for (size_t v = 0; v + 1 < down.size() && eye.tried < kMostQuads; ++v, ++eye.tried) {
                Quad quad{{blend, n.texture, glare ? 1 : n.blend == -2 ? 0 : n.blend, glare ? Vec{} : Vec{n.glare[0], n.glare[1], n.glare[2]}}, {}};
                bool good = blend >= 0 && blend <= 2 && file->textures[n.texture] >= 0;
                const float middle[2]{(across[u] + across[u + 1]) * (uv[1] - uv[0]) * .5f + uv[0], (down[v] + down[v + 1]) * (uv[3] - uv[2]) * .5f + uv[2]};
                for (size_t k = 0; k < 4; ++k) {
                    const float s = across[u + (k & 1)], t = down[v + (k >> 1)];
                    EffectCorner& to = quad.corners[k];
                    to.at = moved({mixed(at, 0, s, t), mixed(at, 1, s, t), mixed(at, 2, s, t)}, to_game, 1);
                    for (size_t i = 0; i < 4; ++i) to.colour[i] = std::clamp(mixed(colours, i, s, t) * (glare && i < 3 ? n.glare[i] * file->glare : 1), 0.f, 1.f), good &= std::isfinite(to.colour[i]);
                    to.uv = {on_picture((uv[1] - uv[0]) * s + uv[0], middle[0], n.edges[0]), on_picture((uv[3] - uv[2]) * t + uv[2], middle[1], n.edges[1])};
                    for (const float number : {to.at[0], to.at[1], to.at[2], to.uv[0], to.uv[1]}) good &= std::isfinite(number);
                }
                if (good) eye.quads.push_back(quad);
            }
    }

    // Corners: top left, top right, bottom left, bottom right.
    void quad(Eye& eye, const Item& item, const std::array<Vec, 4>& at, const std::array<Four, 4>& colours, const std::array<float, 4>& uv, bool grows = false) const {
        pieces(eye, item, at, colours, uv, false);
        const Node& n = *item.node;
        if (!(file->glare > 0) || n.blend == -2 || !(n.glare[0] > 0 || n.glare[1] > 0 || n.glare[2] > 0)) return;
        const float by = grows ? file->glare_size : 1;
        std::array<Vec, 4> wide;
        for (size_t i = 0; i < 3; ++i) {
            const float middle = (at[0][i] + at[1][i] + at[2][i] + at[3][i]) / 4;
            for (size_t k = 0; k < 4; ++k) wide[k][i] = (at[k][i] - middle) * by + middle;
        }
        pieces(eye, item, wide, colours, uv, true);
    }

    const Four& last_colour(const Item& item) const { return item.colours[(item.node->flags & (kSecondColour | kNoSpin)) == kSecondColour]; }

    void draw_quad(const Item& item, Eye& eye) const {
        Matrix m;
        if (!facing(item, eye, m)) return;
        const float w = item.sides[0], h = item.sides[1], top = item.node->flags & kOwnSides ? item.size : w;
        const Four &a = item.colours[0], &b = last_colour(item);
        quad(eye, item, {moved({-top, h, 0}, m, 1), moved({top, h, 0}, m, 1), moved({-w, -h, 0}, m, 1), moved({w, -h, 0}, m, 1)}, {a, a, b, b},
             {item.offset[0], item.offset[0] + item.extent[0], item.offset[1], item.offset[1] + item.extent[1]}, true);
    }

    void draw_cone(const Item& item, Eye& eye) const {
        const Node& n = *item.node;
        const int64_t count = n.cones;
        if (count < 2) return;
        int64_t shown = count;
        if (item.cone_life > 0) {
            const float step = float(std::max(1, n.cone_step)), part = std::min(1.f, (std::floor(item.age / step) * step + step) / float(item.cone_life));
            shown = std::max<int64_t>(2, std::min(count, int64_t(std::floor(float(count - 1) * part)) + 1));
        }
        Matrix m;
        if (n.facing == Node::kOwn) m = nearer(as_it_is(item), item, eye);
        else if (!facing(item, eye, m)) return;
        const float w = item.sides[0], h = item.sides[1], length = std::max(item.size, w);
        const Four &a = item.colours[0], &b = last_colour(item);
        std::array<Vec, 2> before{};
        float part_before = 0;
        const int64_t first = std::max<int64_t>(0, count - shown);
        for (int64_t i = first; i < count && eye.tried < kMostQuads; ++i) {
            const ConePoint& point = file->cones[size_t(n.cone + i)];
            const bool swapped = n.cone_swapped == 1;
            const float along = (swapped ? -point.along : point.along) * w, part = float(i) / float(count - 1);
            const float right = std::max(swapped ? item.size * point.inner : w * point.outer, 1e-4f), left = std::max(swapped ? w * point.outer : item.size * point.inner, 1e-4f);
            const std::array<Vec, 2> now{moved({along + right, part * length, point.up * h}, m, 1), moved({along - left, part * length, point.up * h}, m, 1)};
            if (i > first) quad(eye, item, {before[0], before[1], now[0], now[1]}, {a, b, a, b}, {item.offset[0], item.offset[0] + item.extent[0], item.offset[1] + part_before * item.extent[1], item.offset[1] + part * item.extent[1]});
            before = now, part_before = part;
        }
    }

    // Out of the middle of a strip to its side, longer in a corner.
    static Vec sideways(const std::vector<Vec>& points, size_t at, bool closed, float half) {
        const size_t last = points.size() - 1;
        const auto normal = [](const Vec& a, const Vec& b) { return direction({a[1] - b[1], b[0] - a[0], 0}, {1, 0, 0}); };
        const auto by = [](const Vec& v, float length) { return Vec{v[0] * length, v[1] * length, 0}; };
        const bool begins = !closed && at == 0, ends = !closed && at == last;
        const Vec after = ends ? Vec{} : normal(points[at], points[at == last ? 0 : at + 1]);
        if (begins) return by(after, half);
        const Vec before = normal(points[at == 0 ? last : at - 1], points[at]);
        if (ends) return by(before, half);
        const Vec middle = direction({before[0] + after[0], before[1] + after[1], 0}, {});
        const float slant = dot(middle, after);
        if (std::abs(slant) < .1f) return by(after, half);
        return by(middle, std::clamp(half / slant, -4 * half, 4 * half));
    }

    void draw_shape(const Item& item, Eye& eye) const {
        const Node& n = *item.node;
        if (n.shapes < 2) return;
        enum { kStands, kFlat, kSlanted, kBand } mode = n.more_flags == 0 || n.more_flags & kAlongStrip ? kFlat : kStands;
        Matrix m;
        if (n.more_flags & kFlatStrip) {
            mode = n.facing == Node::kOutwards ? kBand : kSlanted;
            m = nearer(mode == kBand ? upright(item) : by_axis(item), item, eye);
        } else if (n.facing == Node::kOwn) {
            m = nearer(mode == kFlat ? as_it_is(item) : upright(item), item, eye);
        } else if (!facing(item, eye, m)) {
            return;
        }
        const float w = item.sides[0], half = std::max(item.sides[1], 1e-4f), up = mode == kBand ? item.sides[1] / 2 : item.sides[1];
        std::vector<Vec> points;
        for (const Point& point : std::span(file->shapes).subspan(n.shape, n.shapes)) points.push_back({point.x * w, point.y * w, 0});
        const Vec gap = minus(points.front(), points.back());
        const bool closed = points.size() > 3 && dot(gap, gap) < 1e-4f;
        if (points.size() > 2 && dot(gap, gap) < 1e-4f) points.pop_back();
        std::vector<float> lengths{0};
        for (size_t i = 1; i < points.size() + closed; ++i) {
            const Vec by = minus(points[i % points.size()], points[i - 1]);
            lengths.push_back(lengths.back() + std::sqrt(dot(by, by)));
        }
        const Four &a = item.colours[0], &b = last_colour(item);
        std::array<Vec, 2> before{};
        float part_before = 0;
        for (size_t i = 0; i < lengths.size() && eye.tried < kMostQuads; ++i) {
            const Vec& p = points[i % points.size()];
            const Vec s = mode == kStands ? Vec{} : sideways(points, i % points.size(), closed, half);
            std::array<Vec, 2> now;
            switch (mode) {
                case kStands: now = {{{p[0], half, p[1]}, {p[0], -half, p[1]}}}; break;
                case kFlat: now = {{{p[0] + s[0], p[1] + s[1], 0}, {p[0] - s[0], p[1] - s[1], 0}}}; break;
                case kSlanted: now = {{{p[0] + s[0], p[1] + s[1], -up}, {p[0] - s[0], p[1] - s[1], up}}}; break;
                case kBand: now = {{{p[0] + s[0], up, p[1] + s[1]}, {p[0] - s[0], -up, p[1] - s[1]}}}; break;
            }
            for (Vec& corner : now) corner = moved(corner, m, 1);
            const float part = lengths.back() > kNear ? lengths[i] / lengths.back() : 0;
            if (i) quad(eye, item, {before[0], now[0], before[1], now[1]}, {a, a, b, b}, {item.offset[0] + part_before * item.extent[0], item.offset[0] + part * item.extent[0], item.offset[1], item.offset[1] + item.extent[1]});
            before = now, part_before = part;
        }
    }

    void draw(const std::vector<std::unique_ptr<Item>>& items, Eye& eye) const {
        for (const auto& item : items) {
            if (eye.tried >= kMostQuads) return;
            const Node& n = *item->node;
            if (n.type == Node::kParticle && item->state == Item::kLives && !(n.flags & kHidden) && n.blend != -1) {
                if (n.kind == Node::kQuad) draw_quad(*item, eye);
                else if (n.kind == Node::kShape) draw_shape(*item, eye);
                else if (n.kind == Node::kCone) draw_cone(*item, eye);
            }
            draw(item->children, eye);
        }
    }

    std::vector<EffectDraw> draw_particles(const Matrix& view) const {
        std::vector<EffectDraw> out;
        const auto camera = inverse(times(to_game, view));
        if (!camera) return out;
        Eye eye{*camera, {}, 0};
        draw(roots, eye);
        std::ranges::stable_sort(eye.quads, {}, &Quad::order);
        for (const Quad& quad : eye.quads) {
            const auto& [blend, texture, kind, glare] = quad.order;
            const int32_t image = file->textures[texture];
            if (out.empty() || out.back().image != image || out.back().blend != blend) out.push_back({{}, image, blend, false, true, 10});
            for (const size_t i : {0, 1, 3, 0, 3, 2}) out.back().corners.push_back(quad.corners[i]);
        }
        return out;
    }

    // The value at a whole frame.
    static float at_frame(const std::vector<TrackKey>& keys, float frame, float without) {
        const TrackKey *before = nullptr, *after = nullptr;
        for (const TrackKey& key : keys) {
            const float time = std::trunc(key.time);
            if (time == frame) return key.value;
            if (time < frame) before = &key;
            else if (!after) after = &key;
        }
        if (!before || !after) return before ? before->value : after ? after->value : without;
        const float by = (frame - before->time) / (after->time - before->time), left = 1 - by;
        if (before->type == 1) return left * left * before->value + 2 * left * by * (before->value + before->control) + by * by * after->value;
        return (after->value - before->value) * by + before->value;
    }
    static float at_time(const std::vector<TrackKey>& keys, float time, float without) {
        const float frame = std::floor(time), value = at_frame(keys, frame, without);
        return time == frame ? value : (at_frame(keys, frame + 1, without) - value) * (time - frame) + value;
    }

    std::vector<EffectDraw> draw_model(const Matrix& view) const {
        std::vector<EffectDraw> out;
        const auto camera = inverse(view);
        const Model& shown = *model.model;
        float time = age * model.speed;
        if (part.stop >= 0 && age >= float(part.stop) ? !(part.flags & kEndsSoftly) || time >= shown.end : !model.repeats && time >= shown.end) return out;
        if (const float last = (model.to > 0 ? model.to : shown.end) - 1; model.repeats && !(part.stop >= 0 && age >= float(part.stop)) && time >= last && last > model.from)
            time = std::fmod(time - model.from, last - model.from) + model.from;
        if (!camera || !std::isfinite(time)) return out;

        std::vector<Bone> bones = shown.bones;
        std::vector<ModelMaterial> materials = file->materials;
        for (const KeyedTrack& track : shown.tracks) {
            float* value = nullptr;
            if (!track.target && track.component < 3) {
                Bone& bone = bones[track.index];
                value = &(track.property == 0 ? bone.place : track.property == 1 ? bone.turn : bone.scale)[track.component];
            } else if (track.target && (track.property == 0 || track.property == 4)) {
                ModelMaterial& material = materials[track.index];
                value = &(track.property ? material.scroll : material.tint)[track.component];
            }
            if (value) *value = at_time(track.keys, time, *value);
        }
        std::vector<Matrix> worlds;
        for (const Bone& bone : bones) {
            worlds.push_back(times(times(scaled(bone.scale[0], bone.scale[1], bone.scale[2]), turned(bone.turn)), shifted(bone.place)));
            if (bone.parent >= 0 && size_t(bone.parent) + 1 < worlds.size()) worlds.back() = times(worlds.back(), worlds[size_t(bone.parent)]);
        }
        const Matrix to = times(times(scaled(scale), attached), to_game);
        for (const Mesh& mesh : shown.meshes) {
            const ModelMaterial& material = materials[mesh.material];
            if (mesh.image < 0) continue;
            const Matrix world = times(worlds[mesh.bone], to);
            const auto back = inverse(world);
            EffectDraw draw{{}, mesh.image, std::min<int32_t>(material.blend, 2), false, true, 0};
            // Colours that are all 0 stand for none, as in effect_packs.cpp.
            const bool tinted = material.tinted && material.tint != Four{};
            const bool coloured = std::ranges::any_of(mesh.vertices, [](const ModelVertex& v) { return v.colour[0] || v.colour[1] || v.colour[2] || v.colour[3]; });
            for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
                std::array<EffectCorner, 3> triangle;
                Vec middle{}, normal{};
                bool good = true;
                for (size_t k = 0; k < 3; ++k) {
                    const ModelVertex& v = mesh.vertices[mesh.indices[i + k]];
                    EffectCorner& corner = triangle[k];
                    corner.at = moved({v.at[0], v.at[1], v.at[2]}, world, 1);
                    Vec n{v.normal[0], v.normal[1], v.normal[2]};
                    if (back) n = {dot(n, row(*back, 0)), dot(n, row(*back, 1)), dot(n, row(*back, 2))};
                    n = direction(n, {});
                    for (size_t c = 0; c < 3; ++c) middle[c] += corner.at[c] / 3, normal[c] += n[c], good &= std::isfinite(corner.at[c]);
                    for (size_t c = 0; c < 4; ++c) corner.colour[c] = std::clamp((coloured ? v.colour[c] : 1) * (tinted ? material.tint[c] : 1), 0.f, 1.f), good &= std::isfinite(corner.colour[c]);
                    for (size_t c = 0; c < 2; ++c) corner.uv[c] = v.uv[c] + (material.scrolls ? material.scroll[c] : 0), good &= std::isfinite(corner.uv[c]);
                }
                if (good && (!material.one_sided || dot(minus(row(*camera, 3), middle), normal) > 0)) draw.corners.insert(draw.corners.end(), triangle.begin(), triangle.end());
            }
            if (!draw.corners.empty()) out.push_back(std::move(draw));
        }
        return out;
    }
};

OwnEffectRun::OwnEffectRun(const OwnEffect& effect, uint32_t part, uint32_t seed) : state_(std::make_unique<State>(effect.file_, part, seed)) {}
OwnEffectRun::OwnEffectRun(OwnEffectRun&&) noexcept = default;
OwnEffectRun& OwnEffectRun::operator=(OwnEffectRun&&) noexcept = default;
OwnEffectRun::~OwnEffectRun() = default;
void OwnEffectRun::step(float age, const Matrix& placement) { state_->step(age, placement); }
std::vector<EffectDraw> OwnEffectRun::draw(const Matrix& view) const { return state_->model.model ? state_->draw_model(view) : state_->draw_particles(view); }

}  // namespace rb2::modloader
