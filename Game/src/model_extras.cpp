#include "model_extras.h"

#include <bit>
#include <cmath>
#include <cstring>
#include <mutex>
#include <unordered_map>

#include <rex/kernel/heap.h>
#include <rex/kernel/thread_state.h>
#include <rex/logging/log_category.h>

#include "../../PortNative/paths.h"
#include "giants.h"
#include "hook.h"
#include "mods.h"

namespace {

using namespace rb2::modloader;

float get_float(const Memory& memory, uint32_t at) { return std::bit_cast<float>(memory.get(at)); }

struct Model {
    static constexpr uint32_t kSkeleton = 100, kBones = 104, kTurn = 272, kPlace = 112, kPoses = 176, kLocals = 180, kWorld = 184, kNextPoses = 80, kEyes = 708, kMouth = 712, kGlow = 1332, kEyeState = 736, kMouthState = 772;
};
// Who wears a model: a place of the fight, which begins with a copy of what the game sets it up with.
struct Place {
    static constexpr uint32_t kPlaces = 8, kSize = 2284, kCharacter = 8, kCostume = 12, kDamaged = 40, kModel = 52, kVertexFile = 64;
};

struct Wearer {
    uint32_t character = 0, costume = 0;  // costumes from 1 up; nobody has costume 0
    bool damaged = false;
    bool operator==(const Wearer&) const = default;
};

uint32_t place_of(const Memory& memory, uint32_t model) {
    const uint32_t battle = memory.get(0x8264C31C), fight = battle ? memory.get(battle + 60) : 0;
    for (uint32_t place = fight; fight && place < fight + Place::kPlaces * Place::kSize; place += Place::kSize)
        if (memory.get(place + Place::kModel) == model) return place;
    return 0;
}

Wearer wearer_of(const Memory& memory, uint32_t model) {
    if (const uint32_t place = place_of(memory, model)) return {memory.get(place + Place::kCharacter), memory.get(place + Place::kCostume) + 1, memory.get(place + Place::kDamaged) != 0};
    return {};
}

// Calls (folder of the mod, number) with what the files beside a model call its character; the game's own has no folder.
auto with_name_of(const Wearer& wearer, const auto& use) {
    if (const auto* const added = GetAddedCharacters())
        for (const auto& form : added->forms())
            if (form.id == wearer.character) return use(form.form->mod->folder, form.form->number);
    return use(std::filesystem::path(), wearer.character);
}

const ModelFace* face_of(const Wearer& wearer) {
    return with_name_of(wearer, [&](const std::filesystem::path& folder, uint32_t number) { return GetModelFiles().face(folder, number, wearer.costume, wearer.damaged); });
}

// A model whose face is moved: where its bones are in the model, and what it shows.
struct Face {
    Wearer wearer;
    uint32_t skeleton = 0;
    const ModelFace* file = nullptr;
    std::vector<uint32_t> bones;  // of the model, or kNone
    struct Region {
        std::vector<BonePose> from, now;
        float old = 0;  // how much of `from` is still in it
    };
    std::vector<Region> regions;
    static constexpr uint32_t kNone = ~0u;

    Face(const Memory& memory, uint32_t model, const Wearer& now) : wearer(now), skeleton(memory.get(model + Model::kSkeleton)), file(now.costume ? face_of(now) : nullptr) {
        const uint32_t table = skeleton ? memory.get(skeleton + 48) : 0, count = table ? memory.get(table + 4) : 0;
        if (!file || !count || count != memory.get(model + Model::kBones)) return;
        size_t found = 0;
        for (const std::string& name : file->poses.bones) {
            uint32_t bone = 0;
            while (bone < count && name != reinterpret_cast<const char*>(memory.base + memory.get(memory.get(table + 12) + bone * 172 + 4))) ++bone;
            bones.push_back(bone < count ? bone : kNone), found += bone < count;
        }
        REXLOG_INFO("mods: {} moves {} of {} bones", utf8(file->file.filename()), found, bones.size());
        // Another costume's face is only right if it is the same face.
        if (file->costume == wearer.costume ? found > 0 : found == bones.size()) regions.resize(file->poses.regions.size());
    }
};
std::unordered_map<uint32_t, Face> faces;  // by model
std::mutex faces_lock;                     // the game moves its fighters on several threads

void move_face(const Memory& memory, uint32_t model) {
    const Wearer wearer = wearer_of(memory, model);
    const std::lock_guard lock(faces_lock);
    auto known = faces.find(model);
    if (known == faces.end() || known->second.wearer != wearer || known->second.skeleton != memory.get(model + Model::kSkeleton))
        known = faces.insert_or_assign(model, Face(memory, model, wearer)).first;
    Face& face = known->second;
    const uint32_t poses = memory.get(model + Model::kPoses + memory.get(model + Model::kTurn) % 2 * Model::kNextPoses);
    for (size_t i = 0; poses && i < face.regions.size(); ++i) {
        const FaceRegion& region = face.file->poses.regions[i];
        Face::Region& shown = face.regions[i];
        // The game's own pictures of the eyes and the mouth: which one, and how much of the last expression is still there.
        const uint32_t pictures = memory.get(model + (region.mouth ? Model::kMouth : Model::kEyes));
        const uint32_t player = pictures ? memory.get(pictures + 60) : 0, change = pictures ? memory.get(pictures + 56) : 0;
        const float picture = player ? get_float(memory, player + 8) : NAN;
        if (!std::isfinite(picture)) continue;
        const float old = change ? get_float(memory, change + 4) : 0;
        std::vector<BonePose> now = face.file->poses.look(region, picture);
        if (old > shown.old + 1e-4f) shown.from = shown.now;
        if (old > 0 && old <= 1 && shown.from.size() == now.size())
            for (size_t b = 0; b < now.size(); ++b) now[b] = blend(now[b], shown.from[b], old);
        shown.old = std::isfinite(old) ? old : 0;
        for (size_t b = 0; b < now.size(); ++b) {
            const uint32_t bone = face.bones[region.bones[b].bone];
            if (bone == Face::kNone) continue;
            const auto numbers = matrix(now[b]);
            for (uint32_t n = 0; n < numbers.size(); ++n) memory.set(poses + bone * 64 + n * 4, std::bit_cast<uint32_t>(numbers[n]));
        }
        shown.now = std::move(now);
    }
}

// A model with bones that swing.
struct Body {
    Wearer wearer;
    uint32_t skeleton = 0, turn = ~0u;  // `turn` of the last step
    std::vector<SwingBone> bones;
    std::vector<Swing> swings;
    std::vector<Placed> left;  // the bones as they were left then

    Body(const Memory& memory, uint32_t model, const Wearer& now) : wearer(now), skeleton(memory.get(model + Model::kSkeleton)) {
        constexpr uint32_t kRow = 172, kMostBones = 1024;
        const uint32_t table = skeleton ? memory.get(skeleton + 48) : 0, count = table ? memory.get(table + 4) : 0, rows = table ? memory.get(table + 12) : 0;
        if (!now.costume || !count || count > kMostBones || count != memory.get(model + Model::kBones)) return;
        const auto chains = with_name_of(now, [](const std::filesystem::path& folder, uint32_t number) { return GetModelFiles().swings(folder, number); });
        if (chains.empty()) return;
        bones.resize(count);
        for (uint32_t i = 0; i < count; ++i) {
            const uint32_t row = rows + i * kRow, children = memory.get(row + 12), rest = memory.get(row + 16);
            bones[i].name = reinterpret_cast<const char*>(memory.base + memory.get(row + 4));
            if (rest) bones[i].length = std::hypot(get_float(memory, rest + 48), get_float(memory, rest + 52), get_float(memory, rest + 56));
            for (uint32_t c = 0; c < memory.get(row + 8) && c < count; ++c)
                if (const uint32_t child = (memory.get(children + c * 4) - rows) / kRow; child < count && child > i) bones[child].parent = int(i);
        }
        for (const SwingChain* chain : chains)
            if (Swing swing(*chain, bones); !swing.empty()) swings.push_back(std::move(swing));
        REXLOG_INFO("mods: {} of {} chains of bones of {} swing", swings.size(), chains.size(), now.character);
    }
};
std::unordered_map<uint32_t, Body> bodies;  // by model

Placed get_placed(const Memory& memory, uint32_t at) {
    Placed out;
    for (uint32_t row = 0; row < 4; ++row)
        for (uint32_t i = 0; i < 3; ++i) (row < 3 ? out.axes[row] : out.place)[i] = get_float(memory, at + row * 16 + i * 4);
    return out;
}

// `poses`: of all bones, beside their parents.
void move_swings(const Memory& memory, uint32_t model, uint32_t poses) {
    const Wearer wearer = wearer_of(memory, model);
    const std::lock_guard lock(faces_lock);
    auto known = bodies.find(model);
    if (known == bodies.end() || known->second.wearer != wearer || known->second.skeleton != memory.get(model + Model::kSkeleton))
        known = bodies.insert_or_assign(model, Body(memory, model, wearer)).first;
    Body& body = known->second;
    const uint32_t turn = memory.get(model + Model::kTurn);
    if (body.swings.empty()) return;
    std::vector<Placed> local;
    for (uint32_t i = 0; i < body.bones.size(); ++i) local.push_back(get_placed(memory, poses + i * 64));
    if (turn == body.turn && local == body.left) return;
    const std::vector<Placed> before = local;
    for (Swing& swing : body.swings) {
        const std::vector<Placed> pose = place_bones(local, body.bones);
        if (turn != body.turn) swing.step(pose, get_placed(memory, model + Model::kPlace + turn % 2 * Model::kNextPoses));  // the game may do a picture twice
        swing.apply(pose, local);
    }
    body.turn = turn, body.left = local;
    for (uint32_t i = 0; i < local.size(); ++i)
        for (uint32_t row = 0; row < 4; ++row) {
            const Vec3 &to = row < 3 ? local[i].axes[row] : local[i].place, &from = row < 3 ? before[i].axes[row] : before[i].place;
            for (uint32_t n = 0; n < 3; ++n)
                if (to[n] != from[n]) memory.set(poses + i * 64 + row * 16 + n * 4, std::bit_cast<uint32_t>(to[n]));
        }
}

// A file of vertices whose face moves with the shapes of an .szface.
struct Shapes {
    Wearer wearer;
    const ModelShapes* file = nullptr;
    uint32_t turn = ~0u;            // of the last step
    std::vector<float> kept, seen;  // how much each shape shows, and as last written
    struct Point {                  // a vertex, or the place in the picture of one of the eyes
        uint32_t at;
        size_t first, end;  // its moves
        Vec3 rest;
    };
    std::vector<std::vector<Point>> vertices, eyes;  // for each part of the file
    std::array<float, 6> look{};
    std::array<uint32_t, 3> written{};  // to the first vertex

    static Vec3 read(const Memory& memory, uint32_t at, uint32_t numbers) {
        Vec3 out{};
        for (uint32_t i = 0; i < numbers; ++i) out[i] = get_float(memory, at + i * 4);
        return out;
    }
    static void write(const Memory& memory, uint32_t at, std::span<const float> numbers) {
        for (const float number : numbers) memory.set(at, std::bit_cast<uint32_t>(number)), at += 4;
    }

    Shapes(const Memory& memory, const Wearer& now, uint32_t data, uint32_t size) : wearer(now) {
        file = with_name_of(now, [&](const std::filesystem::path& folder, uint32_t number) { return GetModelFiles().shapes_of(folder, number, now.costume, now.damaged); });
        if (!file) return;
        if (find(memory, data, size)) {
            REXLOG_INFO("mods: {} moves the face of {}", utf8(file->file.filename()), now.character);
        } else {
            REXLOG_WARN("mods: {} is ignored: it does not fit the model of {}", utf8(file->file.filename()), now.character);
            file = nullptr;
        }
        written = first(memory);
    }
    // Whether all that the file moves is there.
    bool find(const Memory& memory, uint32_t data, uint32_t size) {
        const auto fits = [&](uint32_t at, uint32_t count, uint32_t stride, uint32_t numbers) { return at + uint64_t(count) * stride + numbers * 4 <= size; };
        for (const auto& part : file->shapes.vertices) {
            auto& points = vertices.emplace_back();
            if (!fits(part.at, part.count, part.stride, 0)) return false;
            for (size_t i = 0; i < part.moves.size(); ++i)
                if (i && part.moves[i].vertex == part.moves[i - 1].vertex) points.back().end = i + 1;
                else if (const uint32_t at = part.at + part.moves[i].vertex * part.stride; !fits(at, 0, 0, 3)) return false;
                else points.push_back({data + at, i, i + 1, read(memory, data + at, 3)});
        }
        for (const auto& part : file->shapes.eye_pictures) {
            auto& points = eyes.emplace_back();
            if (!fits(part.at, part.count, part.stride, 0)) return false;
            for (uint32_t i = 0; i < part.count; ++i)
                if (const uint32_t at = part.at + i * part.stride; !fits(at, 0, 0, 2)) return false;
                else points.push_back({data + at, 0, 0, read(memory, data + at, 2)});
        }
        return true;
    }
    std::array<uint32_t, 3> first(const Memory& memory) const {
        if (!file || vertices.empty() || vertices[0].empty()) return {};
        const uint32_t at = vertices[0][0].at;
        return {memory.get(at), memory.get(at + 4), memory.get(at + 8)};
    }
};
std::unordered_map<uint32_t, Shapes> shapes;  // by the file's place in memory

// shortcut: two fighters with one file of vertices also share the face; give the second one its own vertices when that is seen.
void move_shapes(const Memory& memory, uint32_t model) {
    constexpr uint32_t kPacked = 0x5354504B, kMostBones = 1024;  // STPK
    const uint32_t place = place_of(memory, model), packed = place ? memory.get(place + Place::kVertexFile) : 0;
    if (!packed || memory.get(packed) != kPacked) return;
    const Wearer wearer = wearer_of(memory, model);
    const uint32_t data = packed + memory.get(packed + 16), turn = memory.get(model + Model::kTurn);
    const std::lock_guard lock(faces_lock);
    auto known = shapes.find(data);
    // The game may have loaded the file anew in the same place.
    if (known != shapes.end() && (known->second.wearer != wearer || known->second.first(memory) != known->second.written))
        shapes.erase(known), known = shapes.end();
    if (known == shapes.end()) known = shapes.emplace(data, Shapes(memory, wearer, data, memory.get(packed + 20))).first;
    Shapes& face = known->second;
    const uint32_t count = memory.get(model + Model::kBones), world = memory.get(model + Model::kWorld + turn % 2 * Model::kNextPoses);
    if (!face.file || face.turn == turn || !world || count > kMostBones) return;
    face.turn = turn;

    const FaceShapes& is = face.file->shapes;
    std::vector<Placed> bones;
    for (uint32_t i = 0; i < count; ++i) bones.push_back(get_placed(memory, world + i * 64));
    const uint32_t eye = memory.get(model + Model::kEyeState), mouth = memory.get(model + Model::kMouthState);
    const std::vector<float> now = is.show(bones, eye, mouth, face.kept);
    face.seen.resize(now.size());
    if (!std::ranges::equal(now, face.seen, [](float a, float b) { return std::abs(a - b) <= .002f; })) {
        for (size_t part = 0; part < face.vertices.size(); ++part)
            for (const Shapes::Point& point : face.vertices[part]) {
                Vec3 to = point.rest;
                for (size_t m = point.first; m < point.end; ++m)
                    for (size_t i = 0; i < 3; ++i) to[i] += is.vertices[part].moves[m].by[i] * now[is.vertices[part].moves[m].shape];
                Shapes::write(memory, point.at, to);
            }
        face.seen = now;
        face.written = face.first(memory);
    }
    if (is.looks.empty()) return;
    const auto& look = is.looks[std::min<size_t>(eye, is.eyes.size() - 1) * is.mouths.size() + std::min<size_t>(mouth, is.mouths.size() - 1)];
    if (look == face.look) return;
    face.look = look;
    for (size_t part = 0; part < face.eyes.size(); ++part)
        for (const Shapes::Point& point : face.eyes[part]) Shapes::write(memory, point.at, FaceShapes::look_at(is.eye_pictures[part], look, {point.rest[0], point.rest[1]}));
}

// The look of Raging Blast 1, for costumes whose mod asks for it. As in the original port its shaders are the player's own, and the game sets
// them up the way it does with its own: in a table of 0x510 bytes with their file, then the shaders by number and by name.
constexpr uint32_t kShaders = 0x8264C2C0, kTableSize = 0x510, kFirstShader = 4, kEndOfShaders = 0x42C;
std::unordered_map<uint32_t, uint32_t> first_looks;  // the first game's shader for one of this game's
Hook take_object{0x823B85E0, nullptr}, make_file{0x823BE8A8, nullptr}, open_file{0x823BF058, nullptr}, fill_table{0x82138228, nullptr};

uint32_t first_game_file(const PPCContext& ctx, uint8_t* base) {
    constexpr uint32_t kFileObject = 244, kFlags = 136, kKeep = 1;
    const auto& bytes = GetFirstGameShaders();
    const uint32_t data = bytes.empty() ? 0 : rex::kernel::ThreadState::Get()->GetAddressSpace()->SystemHeapAlloc(uint32_t(bytes.size()), 128);
    const uint32_t file = data ? call(take_object, ctx, base, {kFileObject}) : 0;
    if (!file) return 0;
    const Memory memory{base};
    std::ranges::copy(bytes, base + data);
    call(make_file, ctx, base, {file, data, 0});
    memory.set(file + kFlags, memory.get(file + kFlags) | kKeep);
    call(open_file, ctx, base, {file});
    return file;
}

// Makes the table: (this game's file of shaders).
extern Hook make_shaders;
void MakeShaders(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const PPCContext own = ctx;
    const bool is_new = ctx.r3.u32 && !memory.get(kShaders);
    make_shaders.game(ctx, base);
    const uint32_t table = memory.get(kShaders);
    if (!is_new || !table) return;
    static const uint32_t file = first_game_file(own, base), other = file ? call(take_object, own, base, {kTableSize}) : 0;
    if (!other) return;
    // Filling a table also changes objects that both share, so this game's comes last.
    std::memcpy(base + other, base + table, kTableSize);
    memory.set(other, file), memory.set(kShaders, other);
    call(fill_table, own, base, {file});
    memory.set(kShaders, table);
    call(fill_table, own, base, {own.r3.u32});
    const std::lock_guard lock(faces_lock);
    first_looks.clear();
    for (uint32_t at = kFirstShader; at < kEndOfShaders; at += 4)
        if (const uint32_t from = memory.get(table + at), to = memory.get(other + at); from && to && from != to) first_looks[from] = to;
    REXLOG_INFO("mods: {} shaders of Raging Blast 1", first_looks.size());
}
Hook make_shaders{0x82137C50, MakeShaders};

// Again for each picture, because the game may have made the model anew in the same place; its materials then have the usual shaders.
void change_look(const Memory& memory, uint32_t model) {
    constexpr uint32_t kMaterials = 300, kMaterialList = 404, kMaterial = 20, kMostMaterials = 512;
    const std::lock_guard lock(faces_lock);
    if (first_looks.empty()) return;
    const Wearer wearer = wearer_of(memory, model);
    if (!wearer.costume || !GetAddedCharacters() || !GetAddedCharacters()->first_game_shaders(wearer.character, wearer.costume)) return;
    const uint32_t count = memory.get(model + kMaterials), list = memory.get(model + kMaterialList);
    if (!list || count > kMostMaterials) return;
    const auto change = [&](uint32_t object, uint32_t from, uint32_t end) {
        for (uint32_t at = object + from; object && at < object + end; at += 4)
            if (const auto look = first_looks.find(memory.get(at)); look != first_looks.end()) memory.set(at, look->second);
    };
    for (uint32_t row = list; row < list + count * kMaterial; row += kMaterial) {
        change(memory.get(row), 344, 352), change(memory.get(row + 4), 344, 352);  // for vertices and for pixels, as last drawn
        change(memory.get(row + 8), 20, 44);                                       // and what the game takes these from: three times both
    }
}

// The last step before a model's bones go to their places in the world: (model). Here the game adds what the eyes and the mouth do to them.
extern Hook finish_bones;
void FinishBones(PPCContext& __restrict ctx, uint8_t* base) {
    const uint32_t model = ctx.r3.u32;
    finish_bones.game(ctx, base);
    if (!GetModelFiles().faces.empty()) move_face({base}, model);
    change_look({base}, model);
    MeasureGiant({base}, model);
}
Hook finish_bones{0x8212ACC8, FinishBones};

// Puts the bones of a model where they belong: (what to do). It has the poses beside the parents at 40 and the number of bones at 52.
extern Hook place_model;
void PlaceModel(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t poses = memory.get(ctx.r3.u32 + 40), battle = memory.get(0x8264C31C), fight = battle ? memory.get(battle + 60) : 0;
    const bool any = poses && fight && !(GetModelFiles().swinging.empty() && GetModelFiles().tails.empty());
    for (uint32_t place = fight; any && place < fight + Place::kPlaces * Place::kSize; place += Place::kSize)
        if (const uint32_t model = memory.get(place + Place::kModel); model && memory.get(model + Model::kBones) == memory.get(ctx.r3.u32 + 52) &&
                                                                       memory.get(model + Model::kLocals + memory.get(model + Model::kTurn) % 2 * Model::kNextPoses) == poses) {
            if (!IsGiant(memory, (place - fight) / Place::kSize)) move_swings(memory, model, poses);  // as in the original
            break;
        }
    place_model.game(ctx, base);
}
Hook place_model{0x823E9230, PlaceModel};

// Draws a model: (model, a number for each view). How much it glows is a number in the model.
extern Hook draw_model;
void DrawModel(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t glow = ctx.r3.u32 + Model::kGlow;
    if (!GetModelFiles().shapes.empty()) move_shapes(memory, ctx.r3.u32);
    const Wearer wearer = GetModelFiles().without_glow.empty() ? Wearer() : wearer_of(memory, ctx.r3.u32);
    if (!wearer.costume || with_name_of(wearer, [&](const std::filesystem::path& folder, uint32_t number) { return GetModelFiles().glows(folder, number, wearer.costume); })) return draw_model.game(ctx, base);
    const uint32_t before = memory.get(glow);
    memory.set(glow, 0);
    draw_model.game(ctx, base);
    memory.set(glow, before);
}
Hook draw_model{0x8212C7C0, DrawModel};

Hook* const all[] = {&finish_bones, &place_model, &draw_model, &make_shaders, &take_object, &make_file, &open_file, &fill_table};

}  // namespace

std::span<Hook* const> ModelExtrasHooks() { return all; }
