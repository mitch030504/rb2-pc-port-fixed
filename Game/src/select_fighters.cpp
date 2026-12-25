#include "select_fighters.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <numbers>
#include <optional>
#include <string_view>

#include <rex/kernel/heap.h>
#include <rex/kernel/thread_state.h>

#include "pc_menu.h"
#include "world_draw.h"

namespace {

// Files that the game reads in the background: (pool, path) gives an object, (object, 1) ends it.
Hook load_file{0x823BD2F8, nullptr}, close_file{0x823BD3B8, nullptr};
Hook take_memory{0x823B8908, nullptr}, free_memory{0x823B8BE8, nullptr};  // (heap, size, alignment, 0) gives the block, (heap, block)
enum Pool : uint32_t { kNormal = 0, kSmallGraphics = 2, kGraphics = 3 };
// The game's object for a character outside of a fight.
Hook new_object{0x823B85E0, nullptr}, make_viewer{0x8237B738, nullptr}, end_viewer{0x8237B5D0, nullptr}, build_model{0x8237B938, nullptr}, start_movement{0x8237BA78, nullptr}, set_movement{0x8237BB00, nullptr}, move_model{0x8237BBC0, nullptr},
    place_character{0x823C5F90, nullptr}, draw_character{0x8212C7C0, nullptr}, look_from{0x823D0E08, nullptr}, find_bone{0x823C4FD0, nullptr};
// And its objects for a model that only stands there.
Hook make_pack{0x823BE8A8, nullptr}, add_graphics{0x823BECE0, nullptr}, finish_pack{0x823BF338, nullptr}, make_model{0x823C70B0, nullptr}, add_pack{0x823C7348, nullptr}, draw_model{0x823C7710, nullptr}, end_model{0x823C7120, nullptr}, end_pack{0x823BEB48, nullptr};
constexpr uint32_t kViewerSize = 136, kCharacter = 12, kProjection = 112, kCamera = 116;

constexpr int kNobody = -1;

uint32_t heap(const Memory& memory, uint32_t pool) { return memory.get(0x8264C554 + pool * 4); }

uint32_t scratch() {  // room in the game's memory for a path or a matrix
    static const uint32_t at = rex::kernel::ThreadState::Get()->GetAddressSpace()->SystemHeapAlloc(256, 16);
    return at;
}

struct File {
    uint32_t at = 0;
    void load(PPCContext& ctx, uint8_t* base, Pool pool, const char* path, auto... numbers) {
        const Memory memory{base};
        std::snprintf(reinterpret_cast<char*>(base + scratch()), 128, path, numbers...);
        at = call(load_file, ctx, base, {pool, scratch()});
        if (const uint32_t loader = memory.get(memory.get(0x8264C9B4) + 32); !memory.get(loader + 4)) memory.set(loader + 4, 1);  // it sleeps when it has nothing to do
    }
    void put_into(const Memory& memory, uint32_t place, uint32_t size) const { memory.set(at + 48, place), memory.set(at + 52, size); }  // before it is there
    bool ready(const Memory& memory) const { return !at || memory.get(at + 36) == 4; }
    uint32_t data(const Memory& memory) const { return memory.get(at + 48); }
    // Where the part is whose name has this in it, or 0.
    uint32_t part(const Memory& memory, std::string_view name) const {
        for (uint32_t i = 0, list = data(memory); i < memory.get(list + 8); ++i)
            if (std::string_view(reinterpret_cast<const char*>(memory.base + list + 32 + i * 48)).contains(name)) return list + memory.get(list + 16 + i * 48);
        return 0;
    }
    uint32_t part(const Memory& memory, uint32_t number) const { return data(memory) + memory.get(data(memory) + 16 + number * 48); }
};

// Characters are drawn into the lists of the menus and later ones. As long as this lives, into the one of the big pictures, behind the menus.
// The game reads these numbers at the first character of a picture.
class BehindMenus {
public:
    static constexpr uint32_t kPictures = 8;
    explicit BehindMenus(const Memory& memory) : memory_(memory), numbers_(memory.get(0x8264C2BC) + 16) {
        for (uint32_t i = 0; i < before_.size(); ++i) before_[i] = memory.get(numbers_ + i * 4), memory.set(numbers_ + i * 4, kPictures);
    }
    ~BehindMenus() {
        for (uint32_t i = 0; i < before_.size(); ++i) memory_.set(numbers_ + i * 4, before_[i]);
    }

private:
    const Memory memory_;
    uint32_t numbers_;
    std::array<uint32_t, 5> before_;
};

// A character with a costume: its files and the game's object that draws it.
struct Model {
    int character = kNobody, costume = 0;
    std::array<File, 4> files{};
    uint32_t viewer = 0;
    bool has_loop = false, at_ease = false;
    float height = 0;  // in metres, without the hair

    bool is(int number, int clothes) const { return character == number && costume == clothes; }

    void load(PPCContext& ctx, uint8_t* base, int number, int clothes) {
        character = number, costume = clothes;
        constexpr struct { const char* path; Pool pool; } kFiles[] = {{"battle\\character\\model\\chara_%03d_%dp_model_m.pak", kNormal}, {"battle\\character\\model\\chara_%03d_%dp_model_v.pak", kGraphics},
            {"battle\\character\\model\\chara_%03d_%dp_model_i.pak", kSmallGraphics}, {"battle\\character\\common\\chara_%03d_common_m.pak", kNormal}};
        for (size_t i = 0; i < files.size(); ++i) files[i].load(ctx, base, kFiles[i].pool, kFiles[i].path, character, costume + 1);
    }
    bool loaded(const Memory& memory) const { return std::ranges::all_of(files, [&](const File& file) { return file.ready(memory); }); }

    void build(PPCContext& ctx, uint8_t* base) {
        const Memory memory{base};
        viewer = call(new_object, ctx, base, {kViewerSize});
        call(make_viewer, ctx, base, {viewer});
        call(build_model, ctx, base, {viewer, files[0].part(memory, 0), files[1].part(memory, 0), files[2].part(memory, 0)});
        const uint32_t operate = files[3].part(memory, 0), movements = operate + memory.get(operate + 16);
        call(start_movement, ctx, base, {viewer, 0, kStance, movements});
        for (uint32_t i = 0; i < memory.get(movements + 8); ++i)
            if (std::string_view(reinterpret_cast<const char*>(base + movements + 32 + i * 48)).contains("stand_loop")) {
                has_loop = true;
                call(start_movement, ctx, base, {viewer, 1, i, movements});
                break;
            }
        move(ctx, base, {}, 0);
    }
    // How tall he is: along his bones, because some stand bent.
    void measure(PPCContext& ctx, uint8_t* base) {
        const Memory memory{base};
        move(ctx, base, {}, 0);
        const uint32_t bones = memory.get(body(memory) + 112 + memory.get(body(memory) + 272) % 2 * 80 + 72);
        std::optional<Vec> last;
        for (const char* bone : {"HEAD", "NECK", "SPINE3", "SPINE2", "SPINE1", "WAIST", "HIP_L", "THIGH_L", "CLANK_L", "TOE1_L"}) {
            std::strcpy(reinterpret_cast<char*>(base + scratch()), bone);
            const uint32_t number = call(find_bone, ctx, base, {body(memory), scratch()});
            if (int(number) < 0) continue;
            const Vec place = get_vec(memory, bones + number * 64 + 48);
            if (last) height += length(place - *last);
            last = place;
        }
        height = std::clamp(height, .5f, 4.f);
    }
    void move(PPCContext& ctx, uint8_t* base, Vec place, float turn) const {
        const Memory memory{base};
        const float rows[16] = {std::cos(turn), 0, -std::sin(turn), 0, 0, 1, 0, 0, std::sin(turn), 0, std::cos(turn), 0, place.x, place.y, place.z, 1};
        for (uint32_t i = 0; i < 16; ++i) set_float(memory, scratch() + i * 4, rows[i]);
        call(move_model, ctx, base, {viewer});
        call(place_character, ctx, base, {body(memory), scratch()});
    }
    void stand(PPCContext& ctx, uint8_t* base, bool ease) {
        if ((ease && has_loop) != at_ease) at_ease = !at_ease, call(set_movement, ctx, base, {viewer, at_ease});
    }
    void draw(PPCContext& ctx, uint8_t* base) const { call(draw_character, ctx, base, {body({base}), 0}); }
    void end(PPCContext& ctx, uint8_t* base) {
        if (viewer) call(end_viewer, ctx, base, {viewer, 1});
        for (const File& file : files)
            if (file.at) call(close_file, ctx, base, {file.at, 1});
        *this = {};
    }

private:
    static constexpr uint32_t kStance = 0;
    uint32_t body(const Memory& memory) const { return memory.get(viewer + kCharacter); }
};

// The fighter of one side. The last one stays until the next is there.
class Side {
public:
    void want(int character, int costume) {
        if (character != wanted_ || costume != clothes_) wanted_ = character, clothes_ = costume, rest_ = 0;
    }
    void costume(int number) { want(wanted_, number); }
    int character() const { return wanted_; }
    bool visible() const { return shown_.viewer && wanted_ != kNobody; }
    float height() const { return shown_.height; }

    void tick(PPCContext& ctx, uint8_t* base) {
        const Memory memory{base};
        if (old_.character != kNobody && --keep_ <= 0) old_.end(ctx, base);
        const bool right = next_.is(wanted_, clothes_) || shown_.is(wanted_, clothes_);
        if (++rest_ >= kRest && !right && wanted_ != kNobody && old_.character == kNobody) {
            if (next_.character != kNobody) next_.end(ctx, base);
            if (room(memory)) next_.load(ctx, base, wanted_, clothes_);
            else if (shown_.character != kNobody) old_ = shown_, shown_ = {}, keep_ = kKeep;  // leaves his place first
        }
        if (next_.character == kNobody || !next_.loaded(memory)) return;
        if (!next_.viewer) return next_.build(ctx, base), void(settle_ = 0);
        if (++settle_ < kSettle) return next_.move(ctx, base, {}, 0);
        next_.measure(ctx, base);
        old_ = shown_, shown_ = next_, next_ = {}, keep_ = kKeep;
    }
    void draw(PPCContext& ctx, uint8_t* base, Vec place, float turn) {
        shown_.stand(ctx, base, GetSelectView().at_ease);
        shown_.move(ctx, base, place, turn);
        shown_.draw(ctx, base);
    }
    void end(PPCContext& ctx, uint8_t* base) {
        for (Model* model : {&old_, &shown_, &next_})
            if (model->character != kNobody) model->end(ctx, base);
        *this = {};
    }

private:
    static constexpr int kRest = 10, kSettle = 4, kKeep = 4;  // pictures: that the cursor must rest, that a new model needs to take its pose, that an old one stays after its last
    int wanted_ = kNobody, clothes_ = 0, rest_ = 0, settle_ = 0, keep_ = 0;
    Model old_, shown_, next_;

    // shortcut: room for the biggest fighters of the disc, ask for the sizes of the files when a mod's one is bigger than that
    static bool room(const Memory& memory) {
        constexpr std::array<uint32_t, 4> kNeeded{16 << 20, 0, 4 << 20, 8 << 20};
        for (uint32_t pool = 0; pool < kNeeded.size(); ++pool) {
            uint32_t largest = 0;
            for (uint32_t at = memory.get(heap(memory, pool) + 108); at; at = memory.get(at + 4)) largest = std::max(largest, memory.get(at - 8));
            if (largest < kNeeded[pool]) return false;
        }
        return true;
    }
};

// The camera for the stage and the fighters. As long as a View lives, the game draws with it.
class View {
public:
    static constexpr float kOpening = 35.98f;  // in degrees, from side to side

    View(PPCContext& ctx, uint8_t* base, uint32_t viewer, Vec eye, Vec target) : ctx_(ctx), base_(base), behind_(Memory{base}) {
        const Memory memory{base};
        const uint32_t camera = memory.get(viewer + kCamera), projection = memory.get(viewer + kProjection), state = renderer_state(memory);
        set_vec(memory, scratch(), eye), set_vec(memory, scratch() + 16, target);
        call(push_state, ctx, base, {});
        call(look_from, ctx, base, {camera, scratch(), scratch() + 16});
        set_float(memory, projection + 180, kOpening), set_float(memory, projection + 192, .3f), set_float(memory, projection + 196, 5000), memory.set(projection + 176, 1);
        memory.set(state + 144, camera), memory.set(state + 148, projection);
        memory.set(state + 116, memory.get(state + 116) | 2 | 4), base[state + 15] = 1;
    }
    ~View() { call(pop_state, ctx_, base_, {}); }

private:
    PPCContext& ctx_;
    uint8_t* base_;
    BehindMenus behind_;
};

// A stage from the disc: only its landscape and sky, without what moves or breaks.
class Stage {
public:
    void tick(PPCContext& ctx, uint8_t* base, int number) {
        const Memory memory{base};
        if (number != wanted_) wanted_ = number, rest_ = 0;
        ++rest_;
        if (number_ != wanted_ && number_ >= 0 && rest_ > kRest) end(ctx, base);
        if (number_ < 0 && rest_ > kRest) load(ctx, base);
        if (number_ < 0 || model_ || !std::ranges::all_of(files_, [&](const File& file) { return file.ready(memory); })) return;
        char name[16];
        std::snprintf(name, sizeof name, "map_%02d.", number_);
        const auto part = [&](size_t file, const char* kind) { return files_[file].part(memory, std::string(name) + kind); };
        const uint32_t shapes = part(0, "spr"), textures = part(1, "vram"), corners = part(2, "ioram"), look = part(0, "dat");
        if (!shapes || !textures || !corners || !look) return;
        pack_ = call(new_object, ctx, base, {244});
        call(make_pack, ctx, base, {pack_, shapes, 0});
        call(add_graphics, ctx, base, {pack_, textures, corners});
        call(finish_pack, ctx, base, {pack_});
        model_ = call(new_object, ctx, base, {96});
        call(make_model, ctx, base, {model_});
        call(add_pack, ctx, base, {model_, pack_});
        hide_unseen(memory, memory.get(memory.get(model_ + 68) + 68));
        set_light(memory, look);
    }
    bool visible() const { return model_ && number_ == wanted_; }
    void draw(PPCContext& ctx, uint8_t* base) const { call(draw_model, ctx, base, {model_, renderer_state({base}) - 1568 + 32 + BehindMenus::kPictures * 72}); }
    // Leaves the screen: gives its memory back as well.
    void close(PPCContext& ctx, uint8_t* base) {
        end(ctx, base);
        for (size_t i = 0; i < room_.size(); ++i)
            if (room_[i]) call(free_memory, ctx, base, {heap({base}, kFiles[i].pool), room_[i]});
        *this = {};
    }

private:
    static constexpr int kRest = 20;  // pictures: so many a stage is chosen before it loads, and the one before is not drawn before it goes
    // With the room that the biggest one needs, as the game has it for its fights. Taken once, because the memory of one stage is in pieces after it.
    static constexpr struct { const char* path; Pool pool; uint32_t size, alignment; } kFiles[] = {{"battle\\map\\map%02d_m.pak", kNormal, 0x5A2800, 16}, {"battle\\map\\map%02d_v.pak", kGraphics, 0x26B9000, 4096}, {"battle\\map\\map%02d_i.pak", kSmallGraphics, 0x99F000, 128}};
    int number_ = -1, wanted_ = -1, rest_ = 0;
    std::array<uint32_t, 3> room_{};
    std::array<File, 3> files_{};
    uint32_t pack_ = 0, model_ = 0;

    void end(PPCContext& ctx, uint8_t* base) {
        if (model_) call(end_model, ctx, base, {model_, 1}), call(end_pack, ctx, base, {pack_, 1});
        for (const File& file : files_)
            if (file.at) call(close_file, ctx, base, {file.at, 1});
        number_ = -1, files_ = {}, pack_ = model_ = 0;
    }
    void load(PPCContext& ctx, uint8_t* base) {
        const Memory memory{base};
        for (size_t i = 0; i < room_.size(); ++i)
            if (!room_[i] && !(room_[i] = call(take_memory, ctx, base, {heap(memory, kFiles[i].pool), kFiles[i].size, kFiles[i].alignment, 0}))) return void(rest_ = 0);
        number_ = wanted_;
        for (size_t i = 0; i < files_.size(); ++i) files_[i].load(ctx, base, kFiles[i].pool, kFiles[i].path, number_), files_[i].put_into(memory, memory.get(room_[i] + 16), kFiles[i].size);
    }
    // The walls that nobody sees, the pieces of what can break, its broken state and ships that wait for a fight to move them are parts of the model too.
    static void hide_unseen(const Memory& memory, uint32_t node) {
        constexpr uint32_t kHidden = 2;
        const auto text = [&](uint32_t at) { return std::string_view(at ? reinterpret_cast<const char*>(memory.base + at) : ""); };
        for (; node; node = memory.get(node + 52)) {
            const auto name = text(memory.get(node + 20)), group = text(memory.get(node + 40));
            if (group == "Collision" || name.starts_with("collision") || name == "BREAK_ACTION" || name == "BREAK_AFTER" || name.starts_with("crash_replace") || name == "ship_anim") memory.set(node + 28, memory.get(node + 28) | kHidden);
            else hide_unseen(memory, memory.get(node + 48));
        }
    }
    // What its materials need besides their own values: fog and shine from the stage's file `look`. There is no picture of the shadows here, which puts all in the shadow: so that is as bright as the light.
    void set_light(const Memory& memory, uint32_t look) const {
        struct Constant { uint32_t name, kind, from; };
        constexpr uint32_t kColor = 0x30010, kVector = 0x20010;
        constexpr Constant kConstants[] = {{0x3BCECF44, kColor, 0}, {0x14694B84, kColor, 104}, {0x0D2970BB, kColor, 120}, {0x153261BF, kVector, 88}, {0x2733EB9D, kVector, 72}, {0x19B71197, kVector, 984}, {0x11B5B6EC, kVector, 0}, {0x106D4FE3, kVector, 0}};
        static const uint32_t list = rex::kernel::ThreadState::Get()->GetAddressSpace()->SystemHeapAlloc(256, 16);
        uint32_t at = list + 16;
        for (const Constant& constant : kConstants) {
            memory.set(at, constant.name), memory.set(at + 4, constant.kind);
            const std::array<float, 4> fixed = constant.name == 0x106D4FE3 ? std::array{.5f, -.7071f, .5f, 1.f} : std::array{1.f, 1.f, 1.f, 1.f};  // where the light goes, shine
            for (uint32_t i = 0; i < 4; ++i) memory.set(at + 8 + i * 4, constant.from ? memory.get(look + constant.from + i * 4) : std::bit_cast<uint32_t>(fixed[i]));
            at += 24;
        }
        memory.set(at, 0), memory.set(at + 4, 0);
        memory.set(list, list + 16), memory.set(list + 4, at);
        memory.set(model_ + 72, list), memory.set(model_ + 76, list);
    }
};

// Where the fighters stand on each stage, found in fights and by looking, and how many degrees the camera is turned to the left there.
struct Spot {
    Vec place;
    float turn;
};
constexpr std::array<Spot, 14> kSpots{{{{-26, .21f, -9.2f}, 0}, {{-36.67f, 1.99f, 10.48f}, 90}, {{-35.4f, 3.51f, -28.67f}, 0}, {{-11.39f, 20.97f, 50.91f}, 0}, {{.3f, 0, 13.88f}, 90}, {{-52.3f, 2.12f, 23.85f}, 270}, {{-27.45f, 1.29f, -13.46f}, 270}, {{38, .6f, -78}, 90}, {{72.75f, 38.66f, -35.9f}, 180}, {{10.14f, 14, 17.35f}, 180}, {{6.5f, 0, -8}, 180}, {{0, 10, 0}, 180}, {{-27.28f, 11.5f, 20.37f}, 90}, {{-62, 0, 11.5f}, 105}}};

std::array<Side, 2> sides;
Stage stage;
uint32_t camera = 0;  // a viewer without a character
bool open = false, sparking = false;
constexpr float kUsual = 1.5f;  // height of a fighter
struct Room {
    float middle, width;  // on the screen
} room{640, 1280}, now = room;  // for the fighters; how the camera has it now
float tallest = 0;  // the height that it is set to

extern Hook draw_screen;
void DrawScreen(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t mode = memory.get(memory.get(0x8264C39C) + 4);
    if (!open) open = true, sparking = SparkingSelect() && mode != 5 && mode != 6, tallest = 0;  // 5 and 6 are online
    PPCContext own = ctx;
    draw_screen.game(ctx, base);
    if (!sparking) return;
    float height = 0;
    for (Side& side : sides) {
        side.tick(own, base);
        if (side.visible()) height = std::max(height, side.height());
    }
    if (!camera) camera = call(new_object, own, base, {kViewerSize}), call(make_viewer, own, base, {camera});
    stage.tick(own, base, GetSelectView().stage);
    if (!height) height = tallest ? tallest : kUsual;
    constexpr float kDistance = 4.6f, kApart = .42f, kGlide = .12f, kBothFit = 900;  // so wide on the screen from that distance
    if (!tallest) tallest = height, now = room;
    tallest += (height - tallest) * kGlide, now.middle += (room.middle - now.middle) * kGlide, now.width += (room.width - now.width) * kGlide;
    const float scale = tallest / kUsual, distance = kDistance * scale * std::max(1.f, kBothFit / now.width), pixel = 2 * distance * std::tan(View::kOpening / 2 * float(std::numbers::pi) / 180) / 1280;
    const Spot& spot = kSpots[size_t(GetSelectView().stage)];
    const float turn = spot.turn * float(std::numbers::pi) / 180;
    const Vec back{std::sin(turn), 0, std::cos(turn)}, left{back.z, 0, -back.x};
    const Vec eye = spot.place + back * distance + left * ((now.middle - 640) * pixel) + Vec{0, .66f * tallest, 0};
    const View view{own, base, camera, eye, eye - back};
    if (stage.visible()) stage.draw(own, base);
    static const uint32_t shade = make_texture(base, [](float x, float y) { return color({}, .55f * smooth(1 - std::hypot(x, y))); });
    const bool both = sides[0].visible() && sides[1].visible();
    std::array<Vec, 2> places;
    std::vector<Corner> shadows;
    for (size_t i = 0; i < sides.size(); ++i) {
        places[i] = spot.place + left * (both ? (i ? -kApart : kApart) * scale : 0);
        if (!sides[i].visible()) continue;
        const float size = .45f * sides[i].height();
        for (const auto& [u, v] : {std::pair{0.f, 0.f}, {1.f, 0.f}, {1.f, 1.f}, {0.f, 1.f}}) shadows.push_back({places[i] + Vec{(u * 2 - 1) * size, 0, (v * 2 - 1) * size}, 0xFFFFFFFF, u, v});
    }
    draw(own, base, BehindMenus::kPictures, shade, shadows, {.over = true});
    for (size_t i = 0; i < sides.size(); ++i)
        if (sides[i].visible()) sides[i].draw(own, base, places[i], turn + (i ? .26f : -.26f));
}
Hook draw_screen{0x822A8CB0, DrawScreen};

// The big picture of a player: the character that it shows is the one to stand there, and the picture stays away as soon as he does.
extern Hook draw_picture;
void DrawPicture(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t picture = ctx.r3.u32, side = memory.get(picture + 28);
    if (!sparking || side >= sides.size()) return draw_picture.game(ctx, base);
    const int coming = int(memory.get(picture + 4)), character = coming == kNobody ? int(memory.get(picture + 8)) : coming;
    if (character != sides[side].character()) sides[side].want(character, 0);
    if (!sides[side].visible()) draw_picture.game(ctx, base);
}
Hook draw_picture{0x82377730, DrawPicture};

extern Hook costume_menu;
void CostumeMenu(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t menu = ctx.r3.u32;
    costume_menu.game(ctx, base);
    if (const uint32_t side = memory.get(menu + 56); sparking && side < sides.size()) sides[side].costume(int(memory.get(menu + 132)));
}
Hook costume_menu{0x822AF0E8, CostumeMenu};

extern Hook end_screen;
void EndScreen(PPCContext& __restrict ctx, uint8_t* base) {
    for (Side& side : sides) side.end(ctx, base);
    stage.close(ctx, base);
    if (camera) call(end_viewer, ctx, base, {camera, 1}), camera = 0;
    open = sparking = false;
    end_screen.game(ctx, base);
}
Hook end_screen{0x822A7170, EndScreen};

Hook* const all[] = {&load_file, &close_file, &take_memory, &free_memory, &new_object, &make_viewer, &end_viewer, &build_model, &start_movement, &set_movement, &move_model, &place_character, &draw_character, &look_from, &find_bone, &make_pack, &add_graphics, &finish_pack, &make_model, &add_pack, &draw_model, &end_model, &end_pack, &draw_screen, &draw_picture, &costume_menu, &end_screen};

}  // namespace

std::span<Hook* const> SelectFightersHooks() { return all; }

bool SparkingScreen() { return sparking; }
void SetFightersRoom(float left, float right) { room = {(left + right) / 2, std::max(right - left, 500.f)}; }
