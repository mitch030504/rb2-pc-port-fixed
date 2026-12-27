#include "second_looks.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <span>
#include <string_view>
#include <vector>

#include <rex/logging/log_category.h>

#include "hook.h"
#include "tag_team.h"

namespace {

struct Record {  // a material as the model draws it
    static constexpr uint32_t kCount = 0x19C, kTable = 0x1A0, kSize = 0x2C, kMost = 256, kFirstWord = 4, kWords = 0x10;
};
struct Object {  // a material or a picture of a loaded file
    static constexpr uint32_t kFile = 4, kName = 0x2C, kLook = 0x30, kLookSize = 0x128, kPicture = 0x34;
};
constexpr uint32_t kPictures = 0xD8, kMostPictures = 1024, kPlaceSize = 2284, kPlaceOfPictures = 60;

// The game knows names by a number that is made letter by letter.
constexpr uint32_t longer_name(uint32_t number, std::string_view end) {
    for (const char letter : end) number = number * 137 + uint8_t(letter);
    return number ? number : 1;
}
static_assert(longer_name(1, "#alt") == 0x1A788DBD);

struct Material {
    uint32_t record, object, name;
    std::array<uint8_t, Record::kSize> words;
    std::array<uint8_t, Object::kLookSize> look;
};
struct Picture {
    uint32_t object, name, at;
    std::vector<uint8_t> own, from, to;
};
struct SecondLook {
    uint32_t model = 0;
    float part = 0, goal = 0, step = 1;
    float turn = 0, glow = 0;  // of the materials: a pulse, once a second
    std::vector<Material> materials;
    std::vector<Picture> pictures;
};
SecondLook looks[kMostFighters];  // in Tag Team the fighters of a side take turns in its place

struct Pixels {
    uint32_t at = 0, size = 0, shape = 0, format = 0;
    bool like(const Pixels& other) const { return size && size == other.size && shape == other.shape && format == other.format; }
};
Pixels pixels_of(const Memory& memory, uint32_t object) {
    const uint32_t data = memory.get(object + Object::kPicture);
    return data ? Pixels{memory.get(data + 4), memory.get(data + 12), memory.get(data + 16), memory.base[data + 32]} : Pixels{};
}

// All pictures of a side's model are in one file; a wrong size must not lead out of it.
bool in_file(const Memory& memory, uint32_t side, const Pixels& pixels) {
    const uint32_t battle = memory.get(0x8264C31C), fight = battle ? memory.get(battle + 60) : 0, file = fight ? memory.get(fight + side * kPlaceSize + kPlaceOfPictures) : 0;
    return file && pixels.at >= file && uint64_t(pixels.at) + pixels.size <= uint64_t(file) + memory.get(file + 16) + memory.get(file + 20);
}

void begin(const Memory& memory, uint32_t side, SecondLook& look) {
    const uint32_t count = memory.get(look.model + Record::kCount), table = memory.get(look.model + Record::kTable);
    if (!table || !count || count > Record::kMost) return;
    const auto name = [&](uint32_t object) { return object ? memory.get(object + Object::kName) : 0; };
    const auto record = [&](uint32_t i) { return table + i * Record::kSize; };

    const uint32_t first = memory.get(table), file = first ? memory.get(first + Object::kFile) : 0;
    const uint32_t pictures = file ? memory.get(file + kPictures) : 0, objects = pictures && pictures <= kMostPictures ? memory.get(file + kPictures + 4) : 0;
    const auto add = [&](uint32_t object, uint32_t from, uint32_t to) {
        const Pixels pixels = pixels_of(memory, object), first = pixels_of(memory, from), second = pixels_of(memory, to);
        if (!pixels.like(first) || !pixels.like(second) || !in_file(memory, side, pixels) || !in_file(memory, side, first) || !in_file(memory, side, second)) return;
        const auto copy = [&](const Pixels& of) { return std::vector<uint8_t>(memory.base + of.at, memory.base + of.at + of.size); };
        look.pictures.push_back({object, name(object), pixels.at, copy(pixels), copy(first), copy(second)});
    };
    for (uint32_t i = 0; objects && i < pictures; ++i)
        for (uint32_t j = 0; j < pictures; ++j) {
            const uint32_t object = memory.get(objects + i * 4), other = memory.get(objects + j * 4);
            if (i == j || !name(object) || !name(other)) continue;
            if (name(other) == longer_name(name(object), "#alt")) add(object, object, other);
            if (name(other) == longer_name(name(object), "#fade")) add(other, object, other);
        }

    for (uint32_t i = 0; i < count; ++i)
        for (uint32_t j = 0; j < count; ++j) {
            const uint32_t object = memory.get(record(i)), other = memory.get(record(j));
            if (i == j || !name(object) || name(other) != longer_name(name(object), "#alt")) continue;
            Material& material = look.materials.emplace_back(Material{record(i), object, name(object), {}, {}});
            std::memcpy(material.words.data(), memory.base + record(i), Record::kSize);
            std::memcpy(material.look.data(), memory.base + object + Object::kLook, Object::kLookSize);
            std::memcpy(memory.base + record(i) + Record::kFirstWord, memory.base + record(j) + Record::kFirstWord, 4);
            std::memcpy(memory.base + record(i) + Record::kWords, memory.base + record(j) + Record::kWords, Record::kSize - Record::kWords);
            std::memcpy(memory.base + record(i) + 0x24, memory.base + record(j) + 0x14, 8);  // as the original does
            std::memcpy(memory.base + object + Object::kLook, memory.base + other + Object::kLook, Object::kLookSize);
            break;
        }
    REXLOG_INFO("mods: a second look for {} materials and {} pictures of side {}", look.materials.size(), look.pictures.size(), side);
}

// Only what still is what it was: the game may have loaded another model there.
void put_back(const Memory& memory, SecondLook& look) {
    for (const Material& material : look.materials) {
        if (memory.get(material.record) != material.object || memory.get(material.object + Object::kName) != material.name) continue;
        std::memcpy(memory.base + material.record, material.words.data(), Record::kSize);
        std::memcpy(memory.base + material.object + Object::kLook, material.look.data(), Object::kLookSize);
    }
    for (const Picture& picture : look.pictures) {
        if (memory.get(picture.object + Object::kName) != picture.name) continue;
        if (const Pixels now = pixels_of(memory, picture.object); now.at == picture.at && now.size == picture.own.size()) std::memcpy(memory.base + picture.at, picture.own.data(), picture.own.size());
    }
    look = {};
}

// shortcut: a picture changes bit by bit in small blocks instead of being mixed, so that no format has to be decoded; mix the colours if it looks coarse.
void show(const Memory& memory, const SecondLook& look, float before) {
    constexpr size_t kBlock = 16;
    const auto [low, high] = std::minmax(before, look.part);
    for (const Picture& picture : look.pictures) {
        const std::vector<uint8_t>& from = look.part > before ? picture.to : picture.from;
        for (size_t at = 0; at < from.size(); at += kBlock)
            if (const float turn = float(uint32_t(at / kBlock) * 0x9E3779B1u >> 16) / 65536; turn >= low && turn < high)
                std::memcpy(memory.base + picture.at + at, from.data() + at, std::min(kBlock, from.size() - at));
    }
}

// While a model is drawn, the number that says how much it glows is set for each material: those with a second look glow more. In the first of the two
// loops over the materials the number is read before the one that is asked for here, so it is set for the next.
struct {
    const SecondLook* look = nullptr;
    uint32_t glow = 0;  // where the number is
    float own = 0;
} drawn;
void set_glow(const Memory& memory, uint32_t record) {
    const bool second = std::ranges::contains(drawn.look->materials, record, &Material::record);
    memory.set(drawn.glow, std::bit_cast<uint32_t>(second ? std::max(drawn.look->glow, drawn.own) : drawn.own));
}

extern Hook draw_materials, get_glow;
void DrawMaterials(PPCContext& __restrict ctx, uint8_t* base) {
    const Memory memory{base};
    const uint32_t model = ctx.r3.u32;
    const auto look = std::ranges::find_if(looks, [&](const SecondLook& l) { return model && l.model == model && l.part > 0 && !l.materials.empty(); });
    if (look == std::end(looks)) return draw_materials.game(ctx, base);
    drawn = {look, model + 1332, std::bit_cast<float>(memory.get(model + 1332))};
    set_glow(memory, memory.get(model + Record::kTable));
    draw_materials.game(ctx, base);
    memory.set(drawn.glow, std::bit_cast<uint32_t>(drawn.own));
    drawn = {};
}
Hook draw_materials{0x8212D1C8, DrawMaterials};

void GetGlow(PPCContext& __restrict ctx, uint8_t* base) {
    constexpr uint32_t kFirstLoop = 0x8212DEBC, kSecondLoop = 0x8212E8A4;
    const uint32_t from = uint32_t(ctx.lr), first = ctx.r24.u32, second = ctx.r27.u32;
    const bool ours = drawn.look && ctx.r3.u32 + 1332 == drawn.glow;
    const Memory memory{base};
    if (ours && from == kSecondLoop) set_glow(memory, memory.get(ctx.r3.u32 + Record::kTable) + second);
    get_glow.game(ctx, base);
    if (ours && from == kFirstLoop) set_glow(memory, first + Record::kSize);
}
Hook get_glow{0x8212F928, GetGlow};

Hook* const all[] = {&draw_materials, &get_glow};

void change(const Memory& memory, uint32_t side, SecondLook& look) {
    const float before = look.part;
    if (!before) {
        begin(memory, side, look);
        for (const Picture& picture : look.pictures) std::memcpy(memory.base + picture.at, picture.from.data(), picture.from.size());
    }
    look.part = look.goal > before ? std::min(before + look.step, 1.f) : std::max(before - look.step, 0.f);
    show(memory, look, before);
    if (!look.part) put_back(memory, look);
}

}  // namespace

void SetSecondLook(const Memory& memory, uint32_t side, uint32_t model, bool on, float seconds) {
    SecondLook& look = looks[InPlace(side)];
    if (look.model != model) put_back(memory, look), look.model = model;
    look.goal = on;
    look.step = seconds > 0 && seconds < 10 ? 1 / (seconds * 60) : 1;
}

void TickSecondLook(const Memory& memory, uint32_t side, uint32_t model) {
    SecondLook& look = looks[InPlace(side)];
    for (SecondLook& other : looks)
        if (model && other.model == model && &other != &look) put_back(memory, other);  // of a partner in an earlier fight
    if (!look.model) return;
    if (look.model != model) return put_back(memory, look);
    if (look.part != look.goal) change(memory, side, look);
    if (!look.part) return;
    look.turn = std::fmod(look.turn + 6, 360.f);
    look.glow = (.6f - .1f * std::sin(look.turn * 3.14159265f / 180)) * look.part;
}

std::span<Hook* const> SecondLookHooks() { return all; }
