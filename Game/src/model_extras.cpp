#include "model_extras.h"

#include <bit>
#include <chrono>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>
#include <optional>
#include <set>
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
    static constexpr uint32_t kSkeleton = 100, kBones = 104, kTurn = 272, kPlace = 112, kPoses = 176, kLocals = 180, kWorld = 184, kNextPoses = 80, kAnimator = 88, kEyes = 708, kMouth = 712, kGlow = 1332, kEyeState = 736, kMouthState = 772;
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

constexpr uint32_t kBoneRow = 172;

// The bone above each one of a model, always an earlier one; ~0 without. Empty if the model cannot be read.
std::vector<uint32_t> parents_of(const Memory& memory, uint32_t model) {
    constexpr uint32_t kMostBones = 1024;
    const uint32_t skeleton = memory.get(model + Model::kSkeleton), table = skeleton ? memory.get(skeleton + 48) : 0, count = table ? memory.get(table + 4) : 0, rows = table ? memory.get(table + 12) : 0;
    if (!count || count > kMostBones || count != memory.get(model + Model::kBones)) return {};
    std::vector<uint32_t> parents(count, ~0u);
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t row = rows + i * kBoneRow, children = memory.get(row + 12);
        for (uint32_t c = 0; c < memory.get(row + 8) && c < count; ++c)
            if (const uint32_t child = (memory.get(children + c * 4) - rows) / kBoneRow; child < count && child > i) parents[child] = i;
    }
    return parents;
}

Placed get_placed(const Memory& memory, uint32_t at) {
    Placed out;
    for (uint32_t row = 0; row < 4; ++row)
        for (uint32_t i = 0; i < 3; ++i) (row < 3 ? out.axes[row] : out.place)[i] = get_float(memory, at + row * 16 + i * 4);
    return out;
}

// A model with bones that swing.
struct Body {
    Wearer wearer;
    uint32_t skeleton = 0, turn = ~0u;  // `turn` of the last step
    std::vector<SwingBone> bones;
    Swings swings;
    std::vector<Placed> left;  // the bones as they were left then

    Body(const Memory& memory, uint32_t model, const Wearer& now) : wearer(now), skeleton(memory.get(model + Model::kSkeleton)) {
        const std::vector<uint32_t> parents = parents_of(memory, model);
        const uint32_t count = uint32_t(parents.size()), rows = count ? memory.get(memory.get(skeleton + 48) + 12) : 0;
        if (!now.costume || !count) return;
        const SwingParts parts = with_name_of(now, [](const std::filesystem::path& folder, uint32_t number) { return GetModelFiles().swings(folder, number); });
        if (parts.empty()) return;
        bones.resize(count);
        for (uint32_t i = 0; i < count; ++i) {
            const uint32_t row = rows + i * kBoneRow, rest = memory.get(row + 16);
            bones[i].name = reinterpret_cast<const char*>(memory.base + memory.get(row + 4)), bones[i].parent = int(parents[i]);
            if (rest) bones[i].rest = get_placed(memory, rest);
        }
        swings = Swings(parts, bones);
        REXLOG_INFO("mods: {} of {} chains of bones of {} swing", swings.count(), parts.chains.size() + parts.rigs.size(), now.character);
    }
};
std::unordered_map<uint32_t, Body> bodies;  // by model

uint32_t get_fight(const Memory& memory) {
    const uint32_t battle = memory.get(0x8264C31C);
    return battle ? memory.get(battle + 60) : 0;
}

// What a fighter does, or -1.
int action_of(const Memory& memory, uint32_t side) {
    constexpr uint32_t kFighters = 0x485C, kAction = 0xB90;
    const uint32_t fight = get_fight(memory), fighter = fight ? memory.get(fight + kFighters + side * 4) : 0;
    return fighter ? int(memory.get(fighter + kAction)) : -1;
}

// `poses`: of all bones, beside their parents.
void move_swings(const Memory& memory, uint32_t model, uint32_t side, uint32_t poses) {
    const Wearer wearer = wearer_of(memory, model);
    const std::lock_guard lock(faces_lock);
    auto known = bodies.find(model);
    if (known == bodies.end() || known->second.wearer != wearer || known->second.skeleton != memory.get(model + Model::kSkeleton))
        known = bodies.insert_or_assign(model, Body(memory, model, wearer)).first;
    Body& body = known->second;
    const uint32_t turn = memory.get(model + Model::kTurn);
    if (!body.swings.count()) return;
    std::vector<Placed> local;
    for (uint32_t i = 0; i < body.bones.size(); ++i) local.push_back(get_placed(memory, poses + i * 64));
    if (turn == body.turn && local == body.left) return;
    const std::vector<Placed> before = local;
    const Placed place = get_placed(memory, model + Model::kPlace + turn % 2 * Model::kNextPoses);
    body.swings.move(local, turn == body.turn ? nullptr : &place, action_of(memory, side));  // the game may do a picture twice
    body.turn = turn, body.left = local;
    for (uint32_t i = 0; i < local.size(); ++i)
        for (uint32_t row = 0; row < 4; ++row) {
            const Vec3 &to = row < 3 ? local[i].axes[row] : local[i].place, &from = row < 3 ? before[i].axes[row] : before[i].place;
            for (uint32_t n = 0; n < 3; ++n)
                if (to[n] != from[n]) memory.set(poses + i * 64 + row * 16 + n * 4, std::bit_cast<uint32_t>(to[n]));
        }
}

// Which animation of the game a model plays: known when the game has worked out its pose, for when the bones are placed.
struct Playing {
    std::string name;
    float frame = 0, frames = 0;
};
std::unordered_map<uint32_t, Playing> playing;  // by where the animator of a model has its pose

// A model that brings its own animations.
struct Actor {
    Wearer wearer;
    uint32_t skeleton = 0;
    const OwnClips* file = nullptr;
    std::vector<uint32_t> parents;
    // The last one that the file has goes on for a moment, in case the next animation is only a step on the way to another one.
    Playing last;
    std::chrono::steady_clock::time_point seen{};
    std::set<std::string> missing;  // for the log
};
std::unordered_map<uint32_t, Actor> actors;           // by model
std::map<std::filesystem::path, OwnClips> own_clips;  // of all files that were needed so far

const OwnClips* clips_of(const Wearer& wearer) {
    const ModelName* const file = with_name_of(wearer, [&](const std::filesystem::path& folder, uint32_t number) { return GetModelFiles().clips_of(folder, number, wearer.costume, wearer.damaged); });
    if (!file) return nullptr;
    const auto [known, added] = own_clips.try_emplace(file->file);
    if (added) try {
        known->second = read_own_clips(*file);
        REXLOG_INFO("mods: {} has {} animations", utf8(file->file.filename()), known->second.clips.size());
    } catch (const std::exception& error) {
        REXLOG_WARN("mods: the animations of {} are ignored: {}", utf8(file->file.filename()), error.what());
    }
    return known->second.clips.empty() ? nullptr : &known->second;
}

Matrix get_matrix(const Memory& memory, uint32_t at) {
    Matrix out;
    for (uint32_t i = 0; i < out.size(); ++i) out[i] = get_float(memory, at + i * 4);
    return out;
}

// `poses`: of all bones, beside their parents. The ones that the file does not know stay as the game has them.
void play_own_clip(const Memory& memory, uint32_t model, uint32_t poses) {
    constexpr auto kHold = std::chrono::milliseconds(150);
    const Wearer wearer = wearer_of(memory, model);
    const std::lock_guard lock(faces_lock);
    const uint32_t skeleton = memory.get(model + Model::kSkeleton);
    auto known = actors.find(model);
    if (known == actors.end() || known->second.wearer != wearer || known->second.skeleton != skeleton) {
        known = actors.insert_or_assign(model, Actor{.wearer = wearer, .skeleton = skeleton, .file = wearer.costume ? clips_of(wearer) : nullptr}).first;
        if (known->second.file) known->second.parents = parents_of(memory, model);
    }
    Actor& actor = known->second;
    if (!actor.file || actor.parents.empty()) return;
    const auto now = std::chrono::steady_clock::now();
    const OwnClips::Clip* clip = nullptr;
    constexpr uint32_t kPose = 72;
    const uint32_t animator = memory.get(model + Model::kAnimator);
    if (const auto is = playing.find(animator ? memory.get(animator + kPose) : 0); is != playing.end()) {
        clip = actor.file->find(is->second.name);
        if (clip) actor.last = is->second, actor.seen = now;
        else if (actor.missing.insert(is->second.name).second) REXLOG_INFO("mods: {} has no animation of its own for {}", wearer.character, is->second.name);
    }
    if (!clip && now - actor.seen < kHold) clip = actor.file->find(actor.last.name);
    if (!clip) return;
    const auto own = actor.file->pose(*clip, actor.last.frame, actor.last.frames, actor.parents.size());
    std::vector<Matrix> places;
    for (uint32_t i = 0; i < own.size(); ++i) {
        const Matrix* const parent = actor.parents[i] < i ? &places[actor.parents[i]] : nullptr;
        const uint32_t at = poses + i * 64;
        const auto back = !own[i] ? std::nullopt : parent ? inverse(*parent) : Matrix{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        if (!back) {
            const Matrix local = get_matrix(memory, at);
            places.push_back(parent ? times(local, *parent) : local);
            continue;
        }
        places.push_back(*own[i]);
        const Matrix local = times(*own[i], *back);
        for (uint32_t n = 0; n < local.size(); ++n) memory.set(at + n * 4, std::bit_cast<uint32_t>(local[n]));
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
    FaceShapes::Play play;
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
std::optional<int64_t> wanted_tracks[2];      // for each side: the track to begin with the next picture, or -1 for none

// Whether a track of a face may go on: in skills, and in the intros behind them. The original asks for skills only, although its tracks are made for
// intros; there one would end with its first picture.
bool may_play(const Memory& memory, uint32_t side) {
    constexpr uint32_t kFirst = 165, kActions = 12;
    return uint32_t(action_of(memory, side)) - kFirst < kActions;
}

// Where the head is of the first fighter that is another one.
std::optional<Vec3> other_head(const Memory& memory, uint32_t model) {
    constexpr uint32_t kBoneMap = 0x11C, kHead = 7, kEntry = 12, kBone = 8;
    const uint32_t fight = get_fight(memory);
    for (uint32_t place = fight; fight && place < fight + Place::kPlaces * Place::kSize; place += Place::kSize) {
        const uint32_t other = memory.get(place + Place::kModel);
        if (!other || other == model) continue;
        const uint32_t map = memory.get(other + kBoneMap), entries = map && memory.get(map + 8) > kHead ? memory.get(map + 16) : 0;
        const uint32_t bone = entries ? memory.get(entries + kHead * kEntry + kBone) : ~0u, world = memory.get(other + Model::kWorld + memory.get(other + Model::kTurn) % 2 * Model::kNextPoses);
        if (bone >= memory.get(other + Model::kBones) || !world) return std::nullopt;
        return get_placed(memory, world + bone * 64).place;
    }
    return std::nullopt;
}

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
    const uint32_t eye = memory.get(model + Model::kEyeState), mouth = memory.get(model + Model::kMouthState), side = (place - get_fight(memory)) / Place::kSize;
    if (side < 2 && wanted_tracks[side]) {
        const auto track = std::ranges::find(is.tracks, *wanted_tracks[side], &FaceShapes::Track::id);
        face.play.track = track == is.tracks.end() ? -1 : int(track - is.tracks.begin()), face.play.frame = 0;
        face.kept.clear(), wanted_tracks[side].reset();
    }
    const std::vector<float> now = is.show(bones, eye, mouth, face.kept, face.play);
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
    const auto look = is.look(bones, eye, mouth, face.play, is.follow ? other_head(memory, model) : std::nullopt);
    if (face.play.track >= 0 && (++face.play.frame >= is.tracks[size_t(face.play.track)].frames || side > 1 || !may_play(memory, side))) face.play = {.turned = face.play.turned};
    if (std::ranges::equal(look, face.look, [](float a, float b) { return std::abs(a - b) <= .0002f; })) return;
    face.look = look;
    for (size_t part = 0; part < face.eyes.size(); ++part)
        for (const Shapes::Point& point : face.eyes[part]) Shapes::write(memory, point.at, FaceShapes::look_at(is.eye_pictures[part], look, {point.rest[0], point.rest[1]}));
}

// Whether the model of a side has the track.
bool begin_track(const Memory& memory, uint32_t side, int64_t number) {
    const uint32_t fight = get_fight(memory), model = fight ? memory.get(fight + side * Place::kSize + Place::kModel) : 0;
    const Wearer wearer = model && !GetModelFiles().shapes.empty() ? wearer_of(memory, model) : Wearer();
    if (!wearer.costume) return false;
    const auto* const file = with_name_of(wearer, [&](const std::filesystem::path& folder, uint32_t of) { return GetModelFiles().shapes_of(folder, of, wearer.costume, wearer.damaged); });
    if (!file || file->shapes.tracks.empty()) return false;
    const std::lock_guard lock(faces_lock);
    wanted_tracks[side] = number;
    return std::ranges::contains(file->shapes.tracks, number, &FaceShapes::Track::id);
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

bool has_clips() {
    static const bool any = !GetModelFiles().clips.empty() || std::ranges::any_of(GetModelFiles().models, [](const ModelName& m) { return lower(utf8(m.file.extension())) == ".szchar"; });
    return any;
}

// Works out a pose from the animations that a model plays: (what to do). It has them at 72, 32 bytes each, and how many at 32; the pose at 68.
extern Hook make_pose;
void MakePose(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t clips = memory.get(ctx.r3.u32 + 72), count = std::min(memory.get(ctx.r3.u32 + 32), 16u), poses = memory.get(ctx.r3.u32 + 68);
    if (has_clips() && clips && poses) {
        // The one that counts most: a new animation takes over little by little.
        uint32_t best = 0;
        float most = -1;
        for (uint32_t at = clips; at < clips + count * 32; at += 32) {
            const uint32_t data = memory.get(at), frames = memory.get(at + 8), weights = memory.get(at + 12);
            constexpr uint32_t kHead = 0x28;
            if (!data || !frames || !weights || memory.get(data - 0x1c) != data || memory.get(data - 0x20) <= kHead) continue;
            if (const float weight = get_float(memory, weights); weight >= most) best = at, most = weight;
        }
        const std::lock_guard lock(faces_lock);
        if (!best) {
            playing.erase(poses);
        } else {
            const uint32_t data = memory.get(best);
            const char* const name = reinterpret_cast<const char*>(base + memory.get(data - 0x2c));
            playing[poses] = {std::string(name, strnlen(name, 64)), get_float(memory, memory.get(best + 8)), get_float(memory, data - 0x24)};
        }
    }
    make_pose.game(ctx, base);
}
Hook make_pose{0x823EB080, MakePose};

// Puts the bones of a model where they belong: (what to do). It has the poses beside the parents at 40 and the number of bones at 52.
extern Hook place_model;
void PlaceModel(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t poses = memory.get(ctx.r3.u32 + 40), fight = get_fight(memory);
    const bool clips = has_clips();
    for (uint32_t place = fight; poses && fight && place < fight + Place::kPlaces * Place::kSize; place += Place::kSize)
        if (const uint32_t model = memory.get(place + Place::kModel); model && memory.get(model + Model::kBones) == memory.get(ctx.r3.u32 + 52) &&
                                                                       memory.get(model + Model::kLocals + memory.get(model + Model::kTurn) % 2 * Model::kNextPoses) == poses) {
            if (clips) play_own_clip(memory, model, poses);
            if (const uint32_t side = (place - fight) / Place::kSize; !IsGiant(memory, side)) move_swings(memory, model, side, poses);  // as in the original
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

// The start of an intro: (side, which one), and the start of the voice in it: (intro, side, line). A face with a track for the intro says itself, by
// an event, when the voice comes.
extern Hook start_intro, say_line;
struct {
    uint32_t side = 0;
    bool plays[2]{}, waits[2]{};
    std::optional<PPCContext> held[2];
} intro_lines;
void StartIntro(PPCContext& __restrict ctx, uint8_t* base) {
    const uint32_t side = ctx.r3.u32;
    start_intro.game(ctx, base);
    if (side > 1) return;
    intro_lines.side = side, intro_lines.held[side].reset();
    intro_lines.plays[side] = intro_lines.waits[side] = begin_track({base}, side, 0);
}
Hook start_intro{0x8218F320, StartIntro};
void SayLine(PPCContext& __restrict ctx, uint8_t* base) {
    constexpr uint32_t kFromIntro = 0x822305E8;
    const uint32_t side = intro_lines.side;
    if (ctx.lr != kFromIntro || !intro_lines.waits[side]) return say_line.game(ctx, base);
    intro_lines.waits[side] = false, intro_lines.held[side] = ctx;
    REXLOG_INFO("mods: the voice of side {} waits for its place in the intro", side);
}
Hook say_line{0x8226EE20, SayLine};

Hook* const all[] = {&start_intro, &say_line, &finish_bones, &make_pose, &place_model, &draw_model, &make_shaders, &take_object, &make_file, &open_file, &fill_table};

}  // namespace

void PlayFaceTrack(const Memory& memory, uint32_t side, float number) {
    if (number < 0) intro_lines.plays[side] = false, intro_lines.held[side].reset();
    if (number < 0 || intro_lines.plays[side]) begin_track(memory, side, number == std::floor(number) ? int64_t(std::max(number, -1.f)) : -1);
}

void SayIntroLine(const PPCContext& ctx, uint8_t* base, uint32_t side) {
    if (!intro_lines.held[side]) return;
    PPCContext own = ctx;
    const PPCContext& held = *intro_lines.held[side];
    own.r3 = held.r3, own.r4 = held.r4, own.r5 = held.r5, own.r6 = held.r6, own.r7 = held.r7, own.r8 = held.r8, own.f1 = held.f1, own.f2 = held.f2;
    intro_lines.held[side].reset();
    REXLOG_INFO("mods: the voice of side {} begins", side);
    say_line.game(own, base);
}

std::span<Hook* const> ModelExtrasHooks() { return all; }
