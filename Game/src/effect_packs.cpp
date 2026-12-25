#include "effect_packs.h"

#include <chrono>
#include <map>
#include <mutex>
#include <optional>
#include <set>

#include <rex/logging/log_category.h>
#include <rex/platform/dynlib.h>

#include "../../PortNative/effect_packs.h"
#include "../../PortNative/mod_file.h"
#include "../../PortNative/paths.h"
#include "matrix.h"
#include "mods.h"
#include "other_effects.h"
#include "photo_mode.h"
#include "space_film.h"
#include "world_draw.h"

// An effect of the game's own kind starts a pack: some of its particles are never drawn, but have a mark, the number of the pack and one of what they
// stand for. That is 0 for the effect itself, 1 to 15 for something that begins (1: the attack flies, 2: it hits), 64 to 88 for a bone of the one who
// uses it, and 128 for the opponent. The original's converter makes them.
namespace {

using rb2::modloader::Bytes, rb2::modloader::EffectCorner, rb2::modloader::effect_corners, rb2::modloader::effect_pack, rb2::modloader::effect_picture;
using rb2::modloader::find_effect_packs, rb2::modloader::fit_picture, rb2::modloader::open_mod_file, rb2::modloader::utf8;

constexpr float kSize = 1.18f;  // metres of the game in one of Xenoverse 2, which also has left and right the other way around
constexpr uint32_t kMark = 0x00585652;  // "\0XVR"

struct Library {
    decltype(&xv2fx_open_data) open_data;
    decltype(&xv2fx_last_error) last_error;
    decltype(&xv2fx_texture) texture;
    decltype(&xv2fx_start) start;
    decltype(&xv2fx_stop) stop;
    decltype(&xv2fx_event) event;
    decltype(&xv2fx_step) step;
    decltype(&xv2fx_draw) draw;
    decltype(&xv2fx_command) command;
};

// Null, with a line in the log, when it is not there.
const Library* library() {
    static rex::platform::DynamicLibrary file;
    static Library all{};
    static const bool works = [] {
        const auto get = [](auto& to, const char* name) { return (to = file.GetSymbol<std::remove_reference_t<decltype(to)>>(name)) != nullptr; };
        const bool good = file.LoadNamed("RB2Effects", rex::platform::SymbolResolution::kImmediate) && get(all.open_data, "xv2fx_open_data") && get(all.last_error, "xv2fx_last_error") && get(all.texture, "xv2fx_texture") &&
                          get(all.start, "xv2fx_start") && get(all.stop, "xv2fx_stop") && get(all.event, "xv2fx_event") && get(all.step, "xv2fx_step") && get(all.draw, "xv2fx_draw") && get(all.command, "xv2fx_command");
        if (!good) REXLOG_WARN("mods: no effects from Xenoverse 2, the library RB2Effects cannot be used: {}", file.GetLastError());
        return good;
    }();
    return works ? &all : nullptr;
}

Matrix get_matrix(const Memory& memory, uint32_t at) {
    Matrix out;
    for (uint32_t i = 0; i < 16; ++i) out[i / 4][i % 4] = get_float(memory, at + i * 4);
    return out;
}
bool is_finite(const Matrix& m) {
    return std::ranges::all_of(m, [](const auto& row) { return std::ranges::all_of(row, [](double n) { return std::isfinite(n); }); });
}
std::array<float, 16> numbers(const Matrix& m) {
    std::array<float, 16> out;
    for (size_t i = 0; i < 16; ++i) out[i] = float(m[i / 4][i % 4]);
    return out;
}
Vec to_theirs(const auto& at) { return {float(at[0]) / -kSize, float(at[1]) / kSize, float(at[2]) / kSize}; }

// Upright, at this particle and looking the way it does, in the space of Xenoverse 2.
Matrix upright(const Matrix& particle) {
    const double length = std::hypot(particle[2][0], particle[2][2]), x = length < 1e-4 ? 0 : particle[2][0] / length, z = length < 1e-4 ? 1 : particle[2][2] / length;
    const Vec at = to_theirs(particle[3]);
    return {{{-z, 0, -x, 0}, {0, 1, 0, 0}, {x, 0, -z, 0}, {at.x, at.y, at.z, 1}}};
}

class EffectPack {
public:
    explicit EffectPack(uint32_t id) {
        static const std::vector<std::filesystem::path> files = find_effect_packs(GetModloader());
        const std::filesystem::path* const file = effect_pack(files, id);
        if (!file) {
            REXLOG_WARN("mods: there is no .xv2pack with the number {:08X} that an effect asks for", id);
            return;
        }
        const Library* const lib = library();
        if (!lib) return;
        name_ = utf8(file->filename());
        Bytes data;
        try {
            std::istringstream stream = open_mod_file(*file);
            data.assign(std::istreambuf_iterator<char>(stream), {});
        } catch (const std::exception& error) {
            REXLOG_WARN("mods: {} is ignored: {}", name_, error.what());
            return;
        }
        handle_ = lib->open_data(data.data(), int32_t(data.size()));
        std::array<char, 512> problem{};
        lib->last_error(problem.data(), int32_t(problem.size()));
        if (!handle_) REXLOG_WARN("mods: {} is ignored: {}", name_, problem.data());
        else REXLOG_INFO("mods: {} is opened{}{}", name_, problem[0] ? "; " : "", problem.data());
    }
    explicit operator bool() const { return handle_; }
    Xv2FxPack handle() const { return handle_; }

    uint32_t picture(uint8_t* base, int32_t index, int32_t edges, bool dark) {
        const auto [known, added] = pictures_.try_emplace({index, (edges & 15) | (dark ? 16 : 0)});
        if (!added) return known->second;
        try {
            int32_t format = 0, width = 0, height = 0, count = 0;
            std::array<const void*, 16> levels{};
            std::array<int32_t, 16> sizes{};
            if (!library()->texture(handle_, index, &format, &width, &height, &count, levels.data(), sizes.data()) || count < 1) throw std::runtime_error("a picture cannot be read");
            int32_t level = 0;
            const uint32_t most = EffectPictureLimit();
            while (level + 1 < std::min(count, 16) && uint32_t(std::max(width, height)) >> level > most) ++level;
            const uint32_t w = std::max(width >> level, 1), h = std::max(height >> level, 1);
            known->second = PutEffectPicture(base, fit_picture(effect_picture({static_cast<const uint8_t*>(levels[size_t(level)]), size_t(sizes[size_t(level)])}, format, w, h), w, h, most), edges, dark).at;
            if (!known->second) throw std::runtime_error("no memory for its pictures");
        } catch (const std::exception& error) {
            REXLOG_WARN("mods: {}: {}", name_, error.what());
        }
        return known->second;
    }

private:
    Xv2FxPack handle_ = nullptr;
    std::string name_;
    std::map<std::pair<int32_t, int32_t>, uint32_t> pictures_;
};

// One use of the attack that a pack is for. Times are in frames.
struct Move {
    Xv2FxRun run = nullptr;
    uint32_t particle = 0, hit_particle = 0;  // that stand for the effect itself, before and after the hit
    bool hit = false;
    float time = -1, hit_time = 0, fired = -1;
    Vec from;  // where it was fired
    std::set<uint32_t> begun, stopped;
    std::map<uint32_t, Matrix> bones;
    std::optional<Vec> target;
    std::chrono::steady_clock::time_point seen;
};

constexpr std::array<const char*, 25> kBones{"b_C_Base", "b_C_Chest", "b_C_Head", "b_C_Neck1", "b_C_Pelvis", "b_C_Spine1", "b_C_Spine2", "b_R_Hand", "b_L_Hand", "b_R_Elbow", "b_L_Elbow", "b_R_Shoulder", "b_L_Shoulder",
                                             "b_R_Foot", "b_L_Foot", "b_R_Leg1", "b_L_Leg1", "g_C_Head", "g_C_Pelvis", "g_L_Foot", "g_L_Hand", "g_R_Foot", "g_R_Hand", "g_x_CAM", "g_x_LND"};
constexpr uint32_t kFirstBone = 64, kTarget = 128, kFired = 1, kHit = 2, kBase = 0, kChest = 1, kLeftHand = 20, kRightHand = 22;

std::mutex lock;
std::map<uint32_t, EffectPack> packs;
std::map<uint32_t, Move> moves;  // by the number of the pack

void begin(Move& move, uint32_t what) {
    if (move.begun.insert(what).second) library()->event(move.run, int32_t(what));
}

// Where the attack aims. After it was fired the target moves there from the hands, as fast as the attack flies.
std::optional<Vec> aim(const Move& move, float time) {
    if (!move.target) return std::nullopt;
    const Vec at = *move.target + Vec{0, 1 / kSize, 0};
    if (move.fired < 0 || move.hit) return at;
    constexpr float kSpeed = .7f;
    const Vec way = at - move.from;
    return length(way) < 1e-4f ? at : move.from + normalized(way) * std::min(length(way), std::max(time - move.fired, 0.f) * kSpeed);
}

void draw_move(PPCContext& ctx, uint8_t* base, uint32_t list, EffectPack& pack, const Move& move) {
    const Memory memory{base};
    const uint32_t renderer = memory.get(0x8264C9D0);
    const Matrix size{{{-kSize, 0, 0, 0}, {0, kSize, 0, 0}, {0, 0, kSize, 0}, {0, 0, 0, 1}}}, view = get_matrix(memory, memory.get(renderer + 0x6B0) + 16), both = get_matrix(memory, renderer + 0x650);
    const auto camera = inverse(view);
    if (!is_finite(view) || !is_finite(both) || !camera) return;
    Matrix their_view = size * view;
    for (size_t row = 0; row < 4; ++row)
        for (size_t c = 0; c < 3; ++c) their_view[row][c] /= kSize;
    const size_t turned = (*camera * both)[2][3] >= 0 ? 0 : 2;
    for (auto& row : their_view) row[turned] = -row[turned];
    const Matrix m = size * both;
    const bool mirrored = m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]) + (m[1][1] * m[2][2] - m[1][2] * m[2][1]) * m[0][0] - (m[2][2] * m[1][0] - m[1][2] * m[2][0]) * m[0][1] > 0;
    const Vec eye = to_theirs((*camera)[3]);
    const std::array<float, 3> at{eye.x, eye.y, eye.z};
    const int32_t count = library()->draw(move.run, numbers(m).data(), numbers(their_view).data(), at.data());
    for (int32_t i = 0; i < count; ++i) {
        Xv2FxCommand command{};
        if (!library()->command(move.run, i, &command) || !command.vertices || command.vertexCount < 3 || command.textures[0] < 0) continue;
        // The game puts its effects into a picture of their own and that over the scene, so taking light away shows nothing. Black comes close.
        const bool dark = command.state[0] == 2;
        const uint32_t texture = pack.picture(base, command.textures[0], command.samplers[0], dark);
        if (!texture) continue;
        std::vector<Corner> corners;
        for (const EffectCorner& c : effect_corners(command, at, mirrored))
            corners.push_back({{c.at[0] * -kSize, c.at[1] * kSize, c.at[2] * kSize}, dark ? color({}, c.colour[3] * std::max({c.colour[0], c.colour[1], c.colour[2]})) : color({c.colour[0], c.colour[1], c.colour[2]}, c.colour[3]), c.uv[0], c.uv[1]});
        draw(ctx, base, list, texture, corners, {.shape = Shape::kTriangles, .solid = command.state[3] != 0, .over = command.state[2] == 0, .glow = command.state[0] == 1});
    }
}

// The particle `at` of the pack `id` is drawn; it stands for `what`.
void show(PPCContext& ctx, uint8_t* base, uint32_t at, uint32_t id, uint32_t what, uint32_t matrix, uint32_t list) {
    const Memory memory{base};
    const uint32_t effect = memory.get(at + 0x75C);
    const Matrix place = get_matrix(memory, matrix);
    if (!effect || !is_finite(place)) return;
    const float seconds = get_float(memory, effect + 400) * 1000, age = std::isfinite(seconds) ? seconds * 60 : 0;
    const std::lock_guard guard(lock);
    EffectPack& pack = packs.try_emplace(id, id).first->second;
    if (!pack) return;
    Move& move = moves[id];
    const auto now = std::chrono::steady_clock::now();
    bool first = false;
    if (what == 0) {
        // Another particle: the attack is used again, unless it is only seen again for a moment.
        const bool goes_on = move.run && (move.particle == at || age >= 3 || (move.time <= 30 && now - move.seen < std::chrono::milliseconds(300)));
        if (!goes_on) {
            if (move.run) library()->stop(move.run);
            move = {.run = library()->start(pack.handle(), int32_t(at ^ uint32_t(now.time_since_epoch().count()))), .particle = at};
            if (move.run) library()->event(move.run, 0);
            first = true;
        }
        if (move.particle == at) move.seen = now;
    }
    if (!move.run) return;
    if (what && what < 16) {
        const bool begins = !move.begun.contains(what);
        begin(move, what);
        if (begins && what == kFired) {
            const auto left = move.bones.find(kLeftHand), right = move.bones.find(kRightHand), chest = move.bones.find(kChest);
            const auto point = [](const Matrix& m) { return Vec{float(m[3][0]), float(m[3][1]), float(m[3][2])}; };
            if (left != move.bones.end() && right != move.bones.end()) move.fired = move.time, move.from = (point(left->second) + point(right->second)) * .5f;
            else if (chest != move.bones.end()) move.fired = move.time, move.from = point(chest->second);
        }
        if (begins && what == kHit) move.hit = true, move.hit_time = move.time, move.hit_particle = at;
    }
    if (what >= kFirstBone && what < kFirstBone + kBones.size()) move.bones[what - kFirstBone] = upright(place);
    if (what == kTarget) move.target = to_theirs(place[3]);
    if (what != (move.hit ? kHit : 0) || at != (move.hit ? move.hit_particle : move.particle)) return;

    const float time = move.hit ? move.hit_time + age : age, frames = std::min(time - move.time, 6.f);
    const auto known = move.bones.find(kBase);
    const Matrix user = known == move.bones.end() ? upright(place) : known->second;
    if (frames > 0 && !first) {  // effects look for their bones when they start, and those of this picture may still come
        std::vector<Xv2FxActor> bones;
        for (const auto& [bone, own] : move.bones) {
            Matrix turned = user;  // all of them look the way the user does
            turned[3] = own[3];
            Xv2FxActor& actor = bones.emplace_back();
            std::strncpy(actor.name, kBones[bone], sizeof actor.name - 1);
            std::ranges::copy(numbers(turned), actor.transform);
        }
        const auto target = aim(move, time);
        const std::array<float, 3> to = target ? std::array{target->x, target->y, target->z} : std::array<float, 3>{};
        library()->step(move.run, frames, bones.data(), int32_t(bones.size()), numbers(user).data(), target ? to.data() : nullptr);
        move.time = time;
    }
    if (!PhotoHidesEffects()) draw_move(ctx, base, list, pack, move);
}

// Draws one particle of an effect: (particle, corners, matrix, middle, ?).
extern Hook draw_particle;
void DrawParticle(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t particle = ctx.r3.u32, about = memory.get(particle + 96), record = about ? memory.get(about) : 0;
    if (record && SpaceHides(record)) return;
    if (record && DrawOtherEffect(ctx, base, particle, record, ctx.r5.u32)) return;
    if (!record || memory.get(record + 100) != kMark) return draw_particle.game(ctx, base);
    show(ctx, base, particle, (memory.get(record + 104) & 0xFFFF) << 16 | (memory.get(record + 108) & 0xFFFF), memory.get(record + 112), ctx.r5.u32, memory.get(memory.get(0x8264C508) + 52));
}
Hook draw_particle{0x823B1758, DrawParticle};

// Ends an effect: (effect). The game does that with an attack that hits; the one of the pack then has its hit, and goes on once.
extern Hook end_effect;
void EndEffect(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t effect = ctx.r3.u32, about = memory.get(effect + 16);
    if (about && !(memory.get(effect + 0x2C4) & 4)) {
        const uint32_t count = std::min<uint32_t>(base[about + 9], 64);
        for (uint32_t i = 0; i < count; ++i) {
            const uint32_t part = memory.get(effect + 32 + i * 16);
            if (!part || memory.get(part + 0xE4) != kMark) continue;
            const std::lock_guard guard(lock);
            const auto move = moves.find((memory.get(part + 0xE8) & 0xFFFF) << 16 | (memory.get(part + 0xEC) & 0xFFFF));
            if (move == moves.end() || !move->second.run || !move->second.begun.contains(kFired) || !move->second.stopped.insert(effect).second) break;
            begin(move->second, kHit);
            return;
        }
    }
    end_effect.game(ctx, base);
}
Hook end_effect{0x82248200, EndEffect};

Hook* const all[] = {&draw_particle, &end_effect};

}  // namespace

std::span<Hook* const> EffectPackHooks() { return all; }

static uint32_t used = 0;
uint32_t EffectPictureLimit() { return used < (8u << 20) ? 256 : 128; }
Texture PutEffectPicture(uint8_t* base, const rb2::modloader::PlainPicture& plain, int32_t edges, bool dark, Texture into) {
    if (!into.at) {
        into = new_texture(base, plain.width, plain.height, false);
        if (!into.at) return into;
        used += plain.width * plain.height * 4;
        const auto edge = [&](int shift) { return (edges >> shift & 3) == 1 ? 1u : (edges >> shift & 3) == 2 ? 2u : 0u; };
        Memory{base}.set(into.at + 84, Memory{base}.get(into.at + 84) | edge(0) << 10 | edge(2) << 13);
    }
    for (uint32_t i = 0; i < plain.width * plain.height; ++i) {
        const uint8_t* const p = &plain.pixels[i * 4];
        Memory{base}.set(into.pixels + i * 4, dark ? uint32_t(p[3] * std::max({p[0], p[1], p[2]}) / 255) << 24 : uint32_t(p[3]) << 24 | p[0] << 16 | p[1] << 8 | p[2]);
    }
    return into;
}
