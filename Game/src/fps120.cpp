// 120 pictures a second. The game makes 60 draw lists a second. Its draw thread records each list into a Direct3D command buffer, the main thread
// runs that one tick later and shows the picture. Here the draw thread records every list twice: as it is, and with the camera and the objects
// half way back to the last tick. The main thread shows the second one first. Direct3D waits for a refresh before each picture, so with
// gpu.vblank_rate = 120 (pc_menu.cpp) the game still runs 60 ticks a second.
#include "fps120.h"

#include <array>
#include <chrono>
#include <map>
#include <thread>
#include <unordered_map>

#include "frame_skip.h"
#include "matrix.h"
#include "pc_menu.h"
#include "world_draw.h"

namespace {

constexpr uint32_t kMainDevice = 0x8264C9EC, kDrawDevice = 0x8264C9F4, kGraphics = 0x8264C9BC, kLastState = 0x8264C99C, kFirstState = 0x8264B6E4;
// Command buffers of the draw thread: a pool with two halves, one is recorded while the other runs.
constexpr uint32_t kPool = 344, kSize = 0, kHalf = 8, kUsed = 12;

Matrix load(const Memory& memory, uint32_t at) {
    Matrix out;
    for (uint32_t i = 0; i < 16; ++i) out[i / 4][i % 4] = get_float(memory, at + i * 4);
    return out;
}

// The cameras of a list, in the order in which its models use them, two for a divided screen: world to screen.
using Cameras = std::vector<Matrix>;
Cameras cameras, cameras_before, lights;  // lights: what the shadows are drawn with, they stay
std::vector<uint32_t> seen_cameras;
struct Change {
    bool on = false, light = false;
    Matrix back, half;  // screen to world now, world to screen half way
};
std::vector<Change> changes(2);

// Where the models were in the last list, by what they are and how many of the same came before.
struct Model {
    uint32_t part, number;
    auto operator<=>(const Model&) const = default;
};
std::map<Model, Matrix> placed;
struct Move {
    Matrix now, half;
};
std::unordered_map<uint32_t, Move> moves;  // by the data of the draw
const Move* move = nullptr;
std::vector<Loose> loose, loose_before;
constexpr size_t kMostLoose = 256;  // shortcut: the rest moves 60 times a second, raise it if a fight ever has more
bool first_pass = false, in_model = false;

// The game bends the fighters itself and leaves the corners in memory: 32 or 48 bytes each, a place and one or two directions of 4 numbers. Half way between the last tick and this one
// they go into memory of our own, which the graphics unit reads up to two ticks later.
struct Skin {
    std::vector<uint8_t> last;
    uint32_t tick = 0, half = 0;  // half: where the corners half way are, or 0
};
std::unordered_map<uint32_t, Skin> skins;  // by part of a model, whose two meshes take turns
struct Room {
    uint32_t at = 0, tick = 0, used = 0;
    uint8_t* host = nullptr;
    static constexpr uint32_t kTicks = 3, kSize = 3 << 20;
} room;
struct Corners {
    uint32_t place, at, bytes, size;  // size: of a corner
    Corners(const Memory& memory, uint32_t mesh) {
        const uint32_t buffer = memory.get(mesh + 48);
        place = buffer + 4, at = memory.get(place);
        const uint32_t count = memory.get(buffer + 16);
        size = memory.get(buffer + 12) / std::max(count + 1, 1u), bytes = size * count;  // there is room for one more
        if ((size != 32 && size != 48) || size + bytes != memory.get(buffer + 12)) at = 0;
    }
};
bool halfway_picture = false;

bool shown_twice = false;  // the picture half way was shown
struct Extra {
    uint32_t buffer = 0;
    bool recorded = false;
};
std::array<Extra, 2> extras;

using Clock = std::chrono::steady_clock;
// When the computer cannot make the second picture in time, the game gets slower. Then it is left out for a while.
struct {
    double late = 0;  // ms
    uint32_t pause = 0, next_pause = 300, good = 0;  // ticks
    Clock::time_point last;
    bool on() const { return !pause; }
    void tick() {
        const auto now = Clock::now();
        const double time = std::chrono::duration<double, std::milli>(now - last).count(), over = std::clamp(time - 1000 / 60., -1., 17.);
        last = now;
        if (pause && --pause) return;
        late = std::max(0., late + over - .25);
        if (++good > 1800) next_pause = 300, good = 0;
        if (late < 100) return;
        pause = next_pause, next_pause = std::min(next_pause * 2, 3600u), late = good = 0;
    }
} pace;

Hook begin_buffer{0x824A1A50, nullptr}, end_buffer{0x824A1FA8, nullptr}, run_buffer{0x824A23C8, nullptr}, new_buffer{0x824A1568, nullptr}, share_registers{0x8249BFF0, nullptr},
    set_targets{0x823DA100, nullptr}, clear_targets{0x823BD048, nullptr};

void prepare_changes() {
    changes.assign(2, {});
    for (size_t view = 0; view < changes.size() && view < cameras.size() && cameras.size() == cameras_before.size(); ++view)
        if (const auto half = halfway_camera(cameras[view], cameras_before[view])) changes[view] = {true, false, *inverse(cameras[view]), *half};
    for (const auto& light : lights)
        if (const auto back = inverse(light)) changes.push_back({true, true, *back, light});
}

// What a draw is seen with: state -> (..., +20 world to camera, +24 camera to screen).
void find_camera(const Memory& memory, uint32_t state) {
    const uint32_t targets = memory.get(state), view = memory.get(targets + 20), lens = memory.get(targets + 24);
    if (std::ranges::contains(seen_cameras, view)) return;
    seen_cameras.push_back(view);
    const Matrix to_screen = load(memory, lens);
    auto& which = to_screen[2][3] == 1 ? cameras : lights;  // perspective or not
    const Matrix camera = load(memory, view) * to_screen;
    if (which.size() < 2 && !std::ranges::contains(which, camera)) which.push_back(camera);
}

void bend(const Memory& memory, uint32_t part, uint32_t mesh, const Matrix& at, const Matrix& last_at, bool jumped) {
    const Corners now(memory, mesh);
    auto& skin = skins[part];
    if (!now.at || skin.tick == room.tick) return;
    const bool follows = skin.tick + 1 == room.tick && skin.last.size() == now.bytes && !jumped;
    skin.tick = room.tick, skin.half = 0;
    if (const auto back = inverse(halfway(at, last_at)); back && follows && room.used + now.bytes <= room.kSize) {
        // Half way in the world, but as seen from the object half way, so that all parts of a fighter have the same matrix.
        const Matrix from_last = last_at * *back, from_now = at * *back;
        float by[2][4][3];
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 3; ++j) by[0][i][j] = float(from_last[i][j]), by[1][i][j] = float(from_now[i][j]);
        const uint32_t offset = room.tick % room.kTicks * room.kSize + room.used;
        auto* const to = reinterpret_cast<uint32_t*>(room.host + offset);
        const auto* const before = reinterpret_cast<const uint32_t*>(skin.last.data());
        const auto* const after = reinterpret_cast<const uint32_t*>(memory.base + now.at);
        const auto number = [](uint32_t value) { return std::bit_cast<float>(__builtin_bswap32(value)); };
        float farthest = 0;
        for (uint32_t i = 0; i < now.bytes / 4; i += 4) {
            const float w = i % (now.size / 4) ? 0 : 1;
            for (uint32_t j = 0; j < 3; ++j) {
                float place[2];
                for (int k = 0; k < 2; ++k) {
                    const auto* const from = (k ? after : before) + i;
                    place[k] = number(from[0]) * by[k][0][j] + number(from[1]) * by[k][1][j] + number(from[2]) * by[k][2][j] + w * by[k][3][j];
                }
                if (w != 0) farthest = std::max(farthest, std::abs(place[0] - place[1]));
                to[i + j] = __builtin_bswap32(std::bit_cast<uint32_t>((place[0] + place[1]) / 2));
            }
            to[i + 3] = after[i + 3];
        }
        if (farthest < 6) skin.half = room.at + offset, room.used += now.bytes;
    }
    skin.last.assign(memory.base + now.at, memory.base + now.at + now.bytes);
}

constexpr uint32_t kDrawModel = 0x823C94D0;
void find_moves(const Memory& memory, uint32_t list, std::map<Model, Matrix>& now, std::unordered_map<uint32_t, uint32_t>& numbers) {
    for (uint32_t record = memory.get(list + 12); record; record = memory.get(record + 4)) {
        const uint32_t data = memory.get(record + 8), state = memory.get(record + 12), what = memory.get(state + 8);
        if (memory.get(what + 8) != kDrawModel) continue;
        find_camera(memory, state);
        const uint32_t part = memory.get(data + 68), mesh = memory.get(data + 76);
        const Matrix at = load(memory, data);
        const Model model{part, numbers[part]++};
        now[model] = at;
        const auto last = placed.find(model);
        if (last == placed.end()) continue;
        double turned = 0, moved = 0;
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 3; ++j) (i < 3 ? turned : moved) += std::pow(at[i][j] - last->second[i][j], 2);
        const bool jumped = turned > 1 || moved > 36;  // or it is another one
        if (room.at) bend(memory, part, mesh, at, last->second, jumped);
        if (jumped || last->second == at) continue;
        moves[data] = {at, halfway(at, last->second)};
    }
    for (uint32_t child = memory.get(list + 24); child; child = memory.get(child + 4)) find_moves(memory, child, now, numbers);
}

// The draw thread plays all lists: (renderer, copy of its lists).
extern Hook play_lists;
void PlayLists(PPCContext& __restrict ctx, uint8_t* base) {
    if (!Fps120() || !pace.on()) return placed.clear(), loose.clear(), cameras.clear(), ++room.tick, play_lists.game(ctx, base);
    const Memory memory{base};
    const uint32_t thread = ctx.r4.u32 - 96, graphics = memory.get(kGraphics), device = memory.get(kDrawDevice), pool = graphics + kPool, half = memory.get(pool + kHalf);
    PPCContext again = ctx;
    moves.clear(), cameras_before.swap(cameras), cameras.clear(), lights.clear(), seen_cameras.clear();
    ++room.tick, room.used = 0;
    static uint32_t next_try = 0;
    if (!room.at && room.tick >= next_try) {
        next_try = room.tick + 600;
        auto* const heap = rex::kernel::ThreadState::Get()->GetAddressSpace();
        room.at = heap->SystemHeapAlloc(room.kTicks * room.kSize, 4096, rex::kernel::kSystemHeapPhysical);
        room.host = heap->TranslateVirtual<uint8_t*>(room.at);
    }
    if (!room.at) return play_lists.game(ctx, base);  // no memory left
    std::map<Model, Matrix> now;
    std::unordered_map<uint32_t, uint32_t> numbers;
    for (uint32_t list = 0; list < 21; ++list) find_moves(memory, ctx.r4.u32 + list * 72, now, numbers);
    placed.swap(now);
    std::erase_if(skins, [](const auto& skin) { return skin.second.tick != room.tick; });
    prepare_changes();
    loose_before.swap(loose), loose.clear();
    first_pass = true;
    play_lists.game(ctx, base);
    first_pass = false;
    pair_up(loose, loose_before);
    auto& extra = extras[half];
    if (!extra.buffer) {
        PPCContext own = ctx;
        own.r3.u64 = 0, own.r4.u64 = 0x823D9900, own.r5.u64 = 0x8217AC70, own.r6.u64 = 0x823D9960, own.r7.u64 = pool, own.r8.u64 = 0;
        new_buffer.game(own, base);
        extra.buffer = own.r3.u32;
    }
    extra.recorded = extra.buffer && memory.get(pool + kUsed + half * 4) < memory.get(pool + kSize) * 2 / 5;
    if (extra.recorded) {
        call(end_buffer, ctx, base, {device});
        PPCContext own = ctx;
        own.r3.u64 = device, own.r4.u64 = extra.buffer, own.r5.u64 = own.r6.u64 = own.r7.u64 = own.r8.u64 = own.r9.u64 = 0;
        begin_buffer.game(own, base);
        const bool clear = memory.get(thread + 88), targets = memory.get(thread + 92);
        if (targets) call(set_targets, ctx, base, {graphics});
        memory.set(kFirstState, 1);
        if (targets && clear) call(clear_targets, ctx, base, {memory.get(memory.get(memory.get(thread + 84) + 1716) + 164)});
        memory.set(kLastState, 0);
        halfway_picture = true;
        play_lists.game(again, base);
        halfway_picture = false;
    }
}
Hook play_lists{0x823DF9E8, PlayLists};

extern Hook draw_model;
void DrawModel(PPCContext& __restrict ctx, uint8_t* base) {
    in_model = true;
    if (!halfway_picture) return draw_model.game(ctx, base), void(in_model = false);
    const Memory memory{base};
    const uint32_t mesh = memory.get(ctx.r5.u32 + 76);
    const auto skin = skins.find(memory.get(ctx.r5.u32 + 68));
    const bool bent = skin != skins.end() && skin->second.tick == room.tick && skin->second.half;
    const Corners corners(memory, mesh);
    if (const auto found = moves.find(ctx.r5.u32); found != moves.end()) move = &found->second;
    // The address is in the mesh and, for most, already in what the draw is bound to: 16 streams.
    const uint32_t bound = memory.get(ctx.r5.u32 + 80);
    const auto use = [&](uint32_t from, uint32_t to) {
        memory.set(corners.place, to);
        for (uint32_t stream = bound + 256; bound && stream < bound + 512; stream += 16)
            if (memory.get(stream) == from) memory.set(stream, to);
    };
    if (bent) use(corners.at, skin->second.half);
    draw_model.game(ctx, base);
    if (bent) use(skin->second.half, corners.at);
    move = nullptr, in_model = false;
}
Hook draw_model{kDrawModel, DrawModel};

bool alike(const Matrix& a, const Matrix& b) {
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
            if (std::abs(a[i][j] - b[i][j]) > 2e-3 * std::max(1.0, std::abs(b[i][j]))) return false;
    return true;
}

// Four constants of a vertex shader (at), which may be a matrix from an object to the screen.
bool change_matrix(const Memory& memory, uint32_t at, const std::array<uint32_t, 3>& like) {
    const Matrix now = load(memory, at);
    const auto store = [&](const Matrix& to, int columns) {
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < columns; ++j) set_float(memory, at + (i * 4 + j) * 4, float(to[i][j]));
        return true;
    };
    for (const auto& change : changes) {
        if (!change.on) continue;
        const auto world = object_to_world(now, change.back);
        if (!world) continue;
        const bool moved = move && alike(*world, move->now);
        if (change.light && !moved) continue;
        if (!in_model)
            for (const Loose& one : loose)
                if (one.moved && one.like == like && one.at == *world) return store(one.half * change.half, 4);
        return store((moved ? move->half : *world) * change.half, 4);
    }
    if (!move) return false;
    // From the object to the world. The last column may be anything.
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 3; ++j)
            if (std::abs(now[i][j] - move->now[i][j]) > 1e-4 * std::max(1.0, std::abs(now[i][j]))) return false;
    return store(move->half, 3);
}

// What draws now: its shaders and its picture.
std::array<uint32_t, 3> what_draws(const Memory& memory) {
    const uint32_t state = memory.get(kLastState), what = state ? memory.get(state + 8) : 0;
    return what ? std::array{memory.get(what), memory.get(what + 4), memory.get(what + 16)} : std::array<uint32_t, 3>{};
}

void remember_loose(const Memory& memory, uint32_t at, const std::array<uint32_t, 3>& like) {
    const Matrix now = load(memory, at);
    for (const auto& change : changes) {
        if (!change.on || change.light) continue;
        const auto world = object_to_world(now, change.back);
        if (!world) continue;
        if (!alike(*world, {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}}) && loose.size() < kMostLoose) loose.push_back({like, *world});
        return;
    }
}

// Direct3D writes changed constants into the command buffer: (device, a bit for every four, first register, copy of all).
extern Hook write_constants;
void WriteConstants(PPCContext& __restrict ctx, uint8_t* base) {
    constexpr uint32_t kVertexShader = 0x4000;
    const Memory memory{base};
    if (!(halfway_picture || (first_pass && !in_model)) || ctx.r5.u32 != kVertexShader || ctx.r3.u32 != memory.get(kDrawDevice)) return write_constants.game(ctx, base);
    const uint32_t constants = ctx.r6.u32;
    const auto like = what_draws(memory);
    static std::vector<std::pair<uint32_t, std::array<uint8_t, 64>>> changed;
    changed.clear();
    for (uint64_t left = ctx.r4.u64; left;) {
        const int block = std::countl_zero(left);
        left &= ~(1ull << (63 - block));
        const uint32_t at = constants + uint32_t(block) * 64;
        if (first_pass) {
            remember_loose(memory, at, like);
            continue;
        }
        std::array<uint8_t, 64> old;
        std::memcpy(old.data(), base + at, 64);
        if (change_matrix(memory, at, like)) changed.emplace_back(at, old);
    }
    write_constants.game(ctx, base);
    for (const auto& [at, old] : changed) std::memcpy(base + at, old.data(), 64);
}
Hook write_constants{0x824B1B68, WriteConstants};

// Without VSync nothing else keeps the game's speed, which is the number of its pictures.
void wait_for_turn(std::chrono::nanoseconds period) {
    static Clock::time_point next;
    next = std::max(next + period, Clock::now() - period);  // makes up for one late picture, not for more
    std::this_thread::sleep_until(next);
}

constexpr uint32_t kPictureBefore = 15152;  // of Direct3D's device: the place in its commands where the last picture was shown
bool picture_pending(const Memory& memory, uint32_t device) {
    constexpr uint32_t kDone = 10896;
    return int32_t(memory.get(device + kPictureBefore) - memory.get(memory.get(device + kDone))) > 0;
}
bool may_skip() { return LeavesOutPictures() && !(Fps120() && pace.on()); }
FrameSkip skip;

// Shows the picture: (program, refreshes).
extern Hook present;
void Present(PPCContext& __restrict ctx, uint8_t* base) {
    constexpr uint32_t kInterval = 13808, kTwo = 2;
    const Memory memory{base};
    const uint32_t device = memory.get(kMainDevice), interval = memory.get(device + kInterval);
    const auto period = std::chrono::nanoseconds(1'000'000'000 / 60) * std::clamp(ctx.r4.u32, 1u, 4u);
    if (skip.leaves_out()) {
        std::this_thread::sleep_until(skip.not_before(period));
        return skip.tick(Clock::now(), period, false);
    }
    const bool waits = may_skip() && picture_pending(memory, device);
    if (Fps120() && !shown_twice) memory.set(device + kInterval, kTwo);
    if (!VSync()) wait_for_turn(std::chrono::nanoseconds(1'000'000'000 / (shown_twice ? 120 : 60)));
    present.game(ctx, base);
    memory.set(device + kInterval, interval);
    shown_twice = false;
    if (Fps120()) pace.tick();
    if (may_skip()) std::this_thread::sleep_until(skip.not_before(period));
    skip.tick(Clock::now(), period, waits);
}
Hook present{0x823A8400, Present};

// The main thread runs what the draw thread has recorded: (program).
extern Hook run_recorded;
void RunRecorded(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t program = ctx.r3.u32, device = memory.get(kMainDevice);
    if (skip.leave_out(may_skip() && picture_pending(memory, device))) return;
    auto& extra = extras[memory.get(memory.get(kGraphics) + kPool + kHalf)];
    if (extra.recorded) {
        extra.recorded = false;
        call(share_registers, ctx, base, {device, 0, 24, 104});
        call(run_buffer, ctx, base, {device, extra.buffer, 0});
        call(share_registers, ctx, base, {device, 0, 64, 64});
        // Direct3D lets the main thread wait at each picture until the one before it is seen. The second one of a tick need not: that would
        // take half of the time for the next tick.
        const uint32_t earlier = memory.get(device + kPictureBefore);
        if (!VSync()) wait_for_turn(std::chrono::nanoseconds(1'000'000'000 / 120));
        call(present, ctx, base, {program, 1});
        memory.set(device + kPictureBefore, earlier);
        shown_twice = true;
    }
    run_recorded.game(ctx, base);
}
Hook run_recorded{0x823A8350, RunRecorded};

Hook* const all[] = {&begin_buffer, &end_buffer, &run_buffer, &new_buffer, &share_registers, &set_targets, &clear_targets, &play_lists, &draw_model, &write_constants, &present, &run_recorded};

}  // namespace

std::span<Hook* const> Fps120Hooks() { return all; }
