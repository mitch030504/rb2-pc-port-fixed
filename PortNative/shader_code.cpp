#include "shader_code.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <optional>
#include <tuple>

#include "little_reader.h"
#include "sz_file.h"

namespace rb2::modloader {
namespace {

// The numbers are those of Direct3D's own list.
enum Code : uint16_t {
    kAdd = 0, kAnd = 1, kBreak = 2, kBreakC = 3, kCase = 6, kContinue = 7, kContinueC = 8, kDefault = 10, kDerivX = 11, kDerivY = 12, kDiscard = 13, kDiv = 14, kDp2 = 15, kDp3 = 16, kDp4 = 17,
    kElse = 18, kEndIf = 21, kEndLoop = 22, kEndSwitch = 23, kEq = 24, kExp = 25, kFrc = 26, kFtoI = 27, kFtoU = 28, kGe = 29, kIAdd = 30, kIf = 31, kIEq = 32, kIGe = 33, kILt = 34, kIMad = 35,
    kIMax = 36, kIMin = 37, kIMul = 38, kINe = 39, kINeg = 40, kIShl = 41, kIShr = 42, kItoF = 43, kLd = 45, kLog = 47, kLoop = 48, kLt = 49, kMad = 50, kMin = 51, kMax = 52, kCustom = 53,
    kMov = 54, kMovC = 55, kMul = 56, kNe = 57, kNop = 58, kNot = 59, kOr = 60, kResInfo = 61, kRet = 62, kRetC = 63, kRoundNe = 64, kRoundNi = 65, kRoundPi = 66, kRoundZ = 67, kRsq = 68,
    kSample = 69, kSampleL = 72, kSampleD = 73, kSampleB = 74, kSqrt = 75, kSwitch = 76, kSinCos = 77, kUDiv = 78, kULt = 79, kUGe = 80, kUMul = 81, kUMad = 82, kUMax = 83, kUMin = 84,
    kUShr = 85, kUtoF = 86, kXor = 87, kDclResource = 88, kDclTemps = 104, kDclIndexable = 105, kBufInfo = 121, kDerivXCoarse = 122, kDerivYFine = 125, kRcp = 129, kF32toF16 = 130, kF16toF32 = 131,
    kCountBits = 134, kFirstHigh = 135, kFirstLow = 136, kFirstSignedHigh = 137, kUBfe = 138, kIBfe = 139, kBfi = 140, kBfRev = 141, kSwapC = 142, kDclRaw = 161, kDclStructured = 162,
    kLdRaw = 165, kLdStructured = 167
};

// How many places it writes to and how many values it takes, or nothing: not known here.
struct Shape {
    uint8_t out, in;
};
std::optional<Shape> shape_of(uint32_t code) {
    switch (code) {
        case kBreak: case kContinue: case kDefault: case kElse: case kEndIf: case kEndLoop: case kEndSwitch: case kLoop: case kNop: case kRet: return Shape{0, 0};
        case kBreakC: case kCase: case kContinueC: case kDiscard: case kIf: case kRetC: case kSwitch: return Shape{0, 1};
        case kDerivX: case kDerivY: case kDerivXCoarse: case kDerivXCoarse + 1: case kDerivXCoarse + 2: case kDerivYFine: case kExp: case kFrc: case kFtoI: case kFtoU: case kINeg: case kItoF: case kLog:
        case kMov: case kNot: case kRoundNe: case kRoundNi: case kRoundPi: case kRoundZ: case kRsq: case kSqrt: case kUtoF: case kBufInfo: case kRcp: case kF32toF16: case kF16toF32: case kCountBits:
        case kFirstHigh: case kFirstLow: case kFirstSignedHigh: case kBfRev: return Shape{1, 1};
        case kAdd: case kAnd: case kDiv: case kDp2: case kDp3: case kDp4: case kEq: case kGe: case kIAdd: case kIEq: case kIGe: case kILt: case kIMax: case kIMin: case kINe: case kIShl: case kIShr:
        case kLd: case kLt: case kMin: case kMax: case kMul: case kNe: case kOr: case kResInfo: case kULt: case kUGe: case kUMax: case kUMin: case kUShr: case kXor: case kLdRaw: return Shape{1, 2};
        case kIMad: case kMad: case kMovC: case kUMad: case kUBfe: case kIBfe: case kLdStructured: case kSample: return Shape{1, 3};
        case kSampleL: case kSampleB: case kBfi: return Shape{1, 4};
        case kSampleD: return Shape{1, 5};
        case kSinCos: return Shape{2, 1};
        case kIMul: case kUDiv: case kUMul: return Shape{2, 2};
        case kSwapC: return Shape{2, 3};
        default: return {};
    }
}

float as_float(uint32_t bits) { return std::bit_cast<float>(bits); }
uint32_t as_bits(float value) { return std::bit_cast<uint32_t>(value); }
uint32_t truth(bool value) { return value ? ~0u : 0u; }

uint32_t half_bits(float value) {
    const uint32_t sign = as_bits(value) >> 16 & 0x8000;
    const float size = std::fabs(value);
    if (std::isnan(value)) return sign | 0x7e00;
    if (size >= 65536) return sign | 0x7c00;
    if (size < 0x1p-14f) return sign | uint32_t(size * 0x1p24f);
    return sign | ((as_bits(size) >> 13) - (112 << 10));
}

int32_t to_int(float value) { return std::isnan(value) ? 0 : value >= 0x1p31f ? std::numeric_limits<int32_t>::max() : value <= -0x1p31f ? std::numeric_limits<int32_t>::min() : int32_t(value); }
uint32_t to_unsigned(float value) { return !(value > 0) ? 0 : value >= 0x1p32f ? ~0u : uint32_t(value); }

struct Format {
    enum { kFloat, kHalf, kUnsigned, kSigned, kWhole, kSignedWhole } kind;
    uint8_t numbers, bytes;  // how many, and of one
};
std::optional<Format> format_of(uint32_t format) {
    switch (format) {
        case 2: return Format{Format::kFloat, 4, 4};
        case 3: case 4: return Format{Format::kWhole, 4, 4};
        case 6: return Format{Format::kFloat, 3, 4};
        case 7: case 8: return Format{Format::kWhole, 3, 4};
        case 10: return Format{Format::kHalf, 4, 2};
        case 11: return Format{Format::kUnsigned, 4, 2};
        case 12: return Format{Format::kWhole, 4, 2};
        case 13: return Format{Format::kSigned, 4, 2};
        case 14: return Format{Format::kSignedWhole, 4, 2};
        case 16: return Format{Format::kFloat, 2, 4};
        case 17: case 18: return Format{Format::kWhole, 2, 4};
        case 28: case 87: return Format{Format::kUnsigned, 4, 1};
        case 30: return Format{Format::kWhole, 4, 1};
        case 31: return Format{Format::kSigned, 4, 1};
        case 32: return Format{Format::kSignedWhole, 4, 1};
        case 34: return Format{Format::kHalf, 2, 2};
        case 35: return Format{Format::kUnsigned, 2, 2};
        case 36: return Format{Format::kWhole, 2, 2};
        case 37: return Format{Format::kSigned, 2, 2};
        case 38: return Format{Format::kSignedWhole, 2, 2};
        case 41: return Format{Format::kFloat, 1, 4};
        case 42: case 43: return Format{Format::kWhole, 1, 4};
        case 49: return Format{Format::kUnsigned, 2, 1};
        case 54: return Format{Format::kHalf, 1, 2};
        case 56: return Format{Format::kUnsigned, 1, 2};
        case 57: return Format{Format::kWhole, 1, 2};
        case 59: return Format{Format::kSignedWhole, 1, 2};
        case 61: return Format{Format::kUnsigned, 1, 1};
        case 62: return Format{Format::kWhole, 1, 1};
        default: return {};
    }
}

uint32_t word_at(std::span<const uint8_t> bytes, size_t at) {
    uint32_t value = 0;
    if (at + 4 <= bytes.size()) std::memcpy(&value, bytes.data() + at, 4);
    return value;
}

std::array<float, 4> sampled(const ShaderPicture* picture, float u, float v) {
    if (!picture || picture->pixels.empty() || !std::isfinite(u) || !std::isfinite(v)) return {};
    // Every sampler of the original repeats the picture and smooths.
    const auto side = [](float at, uint32_t size) {
        const float place = (at - std::floor(at)) * float(size) + float(size) - 0.5f, whole = std::floor(place);
        return std::tuple(uint32_t(whole) % size, uint32_t(whole + 1) % size, place - whole);
    };
    const auto [x0, x1, x] = side(u, picture->width);
    const auto [y0, y1, y] = side(v, picture->height);
    const auto &a = picture->pixels[y0 * picture->width + x0], &b = picture->pixels[y0 * picture->width + x1], &c = picture->pixels[y1 * picture->width + x0], &d = picture->pixels[y1 * picture->width + x1];
    std::array<float, 4> out;
    for (size_t i = 0; i < 4; ++i) out[i] = (a[i] * (1 - x) + b[i] * x) * (1 - y) + (c[i] * (1 - x) + d[i] * x) * y;
    return out;
}

[[noreturn]] void broken() { throw std::runtime_error("a program of it is broken"); }

}  // namespace

float Lanes::number(uint32_t lane) const { return as_float(at[lane]); }
void Lanes::set(uint32_t lane, float value) { at[lane] = as_bits(value); }
void Lanes::fill(float value) { at.fill(as_bits(value)); }

uint32_t dxgi_value_size(uint32_t format) {
    if (format == 24 || format == 25 || format == 26) return 4;
    const auto known = format_of(format);
    return known ? known->numbers * known->bytes : 0;
}

std::array<uint32_t, 4> dxgi_value(std::span<const uint8_t> bytes, size_t at, uint32_t format) {
    const uint32_t size = dxgi_value_size(format);
    if (!size || at > bytes.size() || size > bytes.size() - at) return {};
    if (format >= 24 && format <= 26) {
        const uint32_t bits = word_at(bytes, at);
        if (format == 25) return {bits & 1023, bits >> 10 & 1023, bits >> 20 & 1023, bits >> 30};
        if (format == 24) return {as_bits(float(bits & 1023) / 1023), as_bits(float(bits >> 10 & 1023) / 1023), as_bits(float(bits >> 20 & 1023) / 1023), as_bits(float(bits >> 30) / 3)};
        return {as_bits(half_float(uint16_t((bits & 2047) << 4))), as_bits(half_float(uint16_t((bits >> 11 & 2047) << 4))), as_bits(half_float(uint16_t((bits >> 22) << 5))), as_bits(1)};
    }
    const Format known = *format_of(format);
    const bool whole = known.kind == Format::kWhole || known.kind == Format::kSignedWhole;
    std::array<uint32_t, 4> out{0, 0, 0, whole ? 1 : as_bits(1)};
    for (size_t i = 0; i < known.numbers; ++i) {
        uint32_t bits = 0;
        std::memcpy(&bits, bytes.data() + at + i * known.bytes, known.bytes);
        const uint32_t unused = 32 - known.bytes * 8u;
        const int32_t with_sign = int32_t(bits << unused) >> unused;
        const float most = float((1ull << (known.bytes * 8 - (known.kind == Format::kSigned))) - 1);
        switch (known.kind) {
            case Format::kFloat: case Format::kWhole: out[i] = bits; break;
            case Format::kSignedWhole: out[i] = uint32_t(with_sign); break;
            case Format::kHalf: out[i] = as_bits(half_float(uint16_t(bits))); break;
            case Format::kUnsigned: out[i] = as_bits(float(bits) / most); break;
            case Format::kSigned: out[i] = as_bits(std::max(float(with_sign) / most, -1.f)); break;
        }
    }
    if (format == 87) std::swap(out[0], out[2]);
    return out;
}

const ShaderCode::Value* ShaderCode::find(std::span<const Value> in, std::string_view name, uint32_t index) {
    const auto same = [](char a, char b) { return (a | 32) == (b | 32); };
    const auto found = std::ranges::find_if(in, [&](const Value& value) { return value.index == index && std::ranges::equal(value.name, name, same); });
    return found == in.end() ? nullptr : &*found;
}

ShaderCode::ShaderCode(std::span<const uint8_t> dxbc) {
    LittleReader in(dxbc);
    if (in.text(4) != "DXBC") throw std::runtime_error("a program of it is not in Direct3D's form");
    in.bytes(24);
    std::span<const uint8_t> code;
    for (uint32_t left = in.count(64, 4); left; --left) {
        const uint32_t at = in.take<uint32_t>();
        if (at > dxbc.size()) broken();
        LittleReader part(dxbc.subspan(at));
        const std::string tag = part.text(4);
        const uint32_t size = part.take<uint32_t>();
        const std::span<const uint8_t> body(part.bytes(size), size);
        if (tag == "SHEX" || tag == "SHDR") code = body;
        if (tag == "DXIL") throw std::runtime_error("a program of it is of shader model 6");
        const bool newer = tag == "ISG1" || tag == "OSG1";
        if (!newer && tag != "ISGN" && tag != "OSGN") continue;
        LittleReader list(body);
        const uint32_t values = list.count(64, newer ? 32 : 24);
        list.bytes(4);
        for (uint32_t i = 0; i < values; ++i) {
            if (newer) list.bytes(4);
            const uint32_t name = list.take<uint32_t>(), index = list.take<uint32_t>();
            list.bytes(8);
            const uint32_t place = list.take<uint32_t>();
            const uint8_t mask = list.take<uint8_t>(), used = list.take<uint8_t>();
            list.bytes(newer ? 6 : 2);
            if (name >= body.size()) broken();
            const char* text = reinterpret_cast<const char*>(body.data()) + name;
            // An input that it never reads need not be there. `used` is the opposite for outputs.
            const bool is_input = tag[0] == 'I';
            if (place < 32) (is_input ? inputs : outputs).push_back({std::string(text, strnlen(text, body.size() - name)), index, place, uint8_t(is_input ? used & 15 : mask & 15)});
        }
    }
    if (code.empty()) broken();
    read_code(code);
}

struct ShaderCode::Reader {
    std::span<const uint32_t> words;
    size_t at = 0;
    struct Area {
        uint32_t first = 0, size = 0;
    };
    Area temps;
    std::vector<std::pair<uint32_t, Area>> arrays;

    uint32_t take() {
        if (at >= words.size()) broken();
        return words[at++];
    }
    Operand operand(int depth = 0) {
        Operand out;
        const uint32_t word = take(), parts = word & 3, dimensions = word >> 20 & 3;
        uint32_t type = word >> 12 & 255;
        if (parts == 3 || depth > 1) broken();
        for (uint32_t i = 0; i < 4; ++i) out.parts[i] = uint8_t(parts == 1 ? 0 : i);
        out.mask = parts == 1 ? 1 : 15;
        if (parts == 2) {
            const uint32_t mode = word >> 2 & 3;
            if (mode == 0) out.mask = word >> 4 & 15;
            if (mode == 1) for (uint32_t i = 0; i < 4; ++i) out.parts[i] = word >> (4 + 2 * i) & 3;
            if (mode == 2) out.parts.fill(word >> 4 & 3);
        }
        for (uint32_t more = word >> 31; more;) {
            const uint32_t extra = take();
            if ((extra & 63) == 1) out.negate = extra >> 6 & 1, out.positive = extra >> 7 & 1;
            more = extra >> 31;
        }
        if (type == 4) {
            out.kind = Operand::kFixed;
            for (uint32_t i = 0; i < (parts == 1 ? 1 : 4); ++i) out.fixed[i] = take();
            return out;
        }
        std::array<uint32_t, 3> index{};
        for (uint32_t i = 0; i < dimensions; ++i) {
            const uint32_t how = word >> (22 + 3 * i) & 7;
            if (how != 0 && how != 2 && how != 3) broken();
            if (how != 2) index[i] = take();
            if (how == 0) continue;
            const Operand by = operand(depth + 1);
            if (i + 1 != dimensions || by.kind != Operand::kRegister || by.moving >= 0 || by.index >= by.size) broken();
            out.moving = int32_t((by.first + by.index) * 4 + by.parts[0]);
        }
        out.index = dimensions ? index[dimensions - 1] : 0;
        const auto in = [&](Area area) { out.kind = Operand::kRegister, out.first = area.first, out.size = area.size; };
        switch (type) {
            case 0: in(temps); break;
            case 1: in({0, 32}); break;
            case 2: in({32, 32}); break;
            case 3: {
                const auto found = std::ranges::find(arrays, index[0], &std::pair<uint32_t, Area>::first);
                if (dimensions != 2 || found == arrays.end()) broken();
                in(found->second);
                break;
            }
            // Shader model 5.1 has one more index in front, the number of the declaration.
            case 6: case 7: out.kind = Operand::kSlot, out.slot = out.index; if (out.moving >= 0) throw std::runtime_error("a program of it chooses between its pictures"); break;
            case 8: if (dimensions < 2) broken(); out.kind = Operand::kNumbers, out.slot = index[dimensions - 2]; break;
            case 9: out.kind = Operand::kTable; break;
            case 12: case 13: case 15: case 38: case 39: break;  // the depth and the like: nothing here uses them
            default: throw std::runtime_error("a program of it uses values of kind " + std::to_string(type) + ", which is not known here");
        }
        return out;
    }
};

void ShaderCode::read_code(std::span<const uint8_t> bytes) {
    if (bytes.size() < 8) broken();
    std::vector<uint32_t> words(bytes.size() / 4);
    std::memcpy(words.data(), bytes.data(), words.size() * 4);
    if (words[1] > words.size() || (words[0] >> 4 & 15) != 5 || words[0] >> 16 > 1) throw std::runtime_error("a program of it is not one for vertices or pixels of shader model 5");
    for_pixels = words[0] >> 16 == 0;
    Reader in{.words = std::span(words).first(words[1]), .temps = {}, .arrays = {}};
    in.at = 2;
    std::vector<uint16_t> open;  // what is not closed yet
    std::vector<size_t> switches;
    while (in.at < in.words.size()) {
        const size_t start = in.at;
        const uint32_t word = in.take(), code = word & 2047;
        const size_t length = code == kCustom ? in.take() : word >> 24 & 127;
        if (length < 1 || length > in.words.size() - start || (code == kCustom && length < 2)) broken();
        for (uint32_t more = code == kCustom ? 0 : word >> 31; more;) more = in.take() >> 31;
        const auto new_registers = [&](uint32_t count) {
            if (count > 4096 || registers_ + count > 4160) throw std::runtime_error("a program of it needs too much memory");
            const Reader::Area out{registers_, count};
            registers_ += count;
            return out;
        };
        if (code == kCustom) {
            if (word >> 11 == 3) table_.assign(in.words.begin() + ptrdiff_t(start + 2), in.words.begin() + ptrdiff_t(start + length));
        } else if (code == kDclTemps) {
            in.temps = new_registers(in.take());
        } else if (code == kDclIndexable) {
            const uint32_t name = in.take();
            in.arrays.emplace_back(name, new_registers(in.take()));
        } else if (code == kDclResource) {
            if (const uint32_t kind = word >> 11 & 31; kind != 1 && kind != 3) throw std::runtime_error("a program of it uses pictures of kind " + std::to_string(kind) + ", which is not known here");
        } else if ((code >= kDclResource && code <= 106) || code == kDclRaw || code == kDclStructured) {
        } else if (const auto shape = shape_of(code)) {
            Step step{uint16_t(code), shape->out, (word >> 13 & 1) != 0, (word >> 18 & 1) != 0, word >> 11 & 3, {}, {}};
            while (in.at < start + length) {
                if (step.operand.size() == 6) broken();
                step.operand.push_back(in.operand());
            }
            if (step.operand.size() != size_t(shape->out + shape->in)) broken();
            for (uint32_t i = 0; i < step.operand.size(); ++i) {
                const Operand& operand = step.operand[i];
                if (i < shape->out ? operand.kind != Operand::kNothing && operand.kind != Operand::kRegister : operand.kind == Operand::kNothing) broken();
                if (operand.kind == Operand::kRegister && operand.moving < 0 && operand.index >= operand.size) broken();
                if (operand.kind == Operand::kNumbers && operand.slot >= 6) broken();
                const bool slot = (code == kLd || code == kLdRaw || code == kResInfo) ? i == 2 : code == kLdStructured ? i == 3 : code == kBufInfo ? i == 1 : code == kSample || (code >= kSampleL && code <= kSampleB) ? i == 2 || i == 3 : false;
                if (slot != (operand.kind == Operand::kSlot) || (slot && operand.slot >= 16)) broken();
            }
            const auto opened_by = [&](std::initializer_list<uint16_t> codes) { return std::ranges::any_of(open, [&](uint16_t one) { return std::ranges::contains(codes, one); }); };
            const auto last = open.empty() ? uint16_t(kNop) : open.back();
            switch (code) {
                case kSwitch: switches.push_back(steps_.size()); [[fallthrough]];
                case kIf: case kLoop: if (open.size() > 64) broken(); open.push_back(uint16_t(code)); break;
                case kElse: if (last != kIf) broken(); open.back() = kElse; break;
                case kEndIf: if (last != kIf && last != kElse) broken(); open.pop_back(); break;
                case kEndLoop: if (last != kLoop) broken(); open.pop_back(); break;
                case kEndSwitch: if (last != kSwitch) broken(); open.pop_back(), switches.pop_back(); break;
                case kCase: if (last != kSwitch || step.operand[0].kind != Operand::kFixed) broken(); steps_[switches.back()].cases.push_back(step.operand[0].fixed[0]); break;
                case kDefault: if (last != kSwitch) broken(); break;
                case kBreak: case kBreakC: if (!opened_by({kLoop, kSwitch})) broken(); break;
                case kContinue: case kContinueC: if (!opened_by({kLoop})) broken(); break;
                default: break;
            }
            steps_.push_back(std::move(step));
        } else {
            throw std::runtime_error("a program of it uses instruction " + std::to_string(code) + ", which is not known here");
        }
        if (in.at > start + length) broken();
        in.at = start + length;
    }
    if (!open.empty()) broken();
}

std::vector<uint32_t> ShaderCode::rows_read(uint32_t slot) const {
    std::vector<uint32_t> out;
    for (const Step& step : steps_)
        for (uint32_t i = 0; i < step.operand.size(); ++i)
            if (step.operand[i].kind == Operand::kNumbers && step.operand[i].slot == slot) out.push_back(step.operand[i].index);
    std::ranges::sort(out);
    out.erase(std::ranges::unique(out).begin(), out.end());
    return out;
}

bool ShaderCode::uses_picture(uint32_t slot) const {
    return std::ranges::any_of(steps_, [&](const Step& step) { return step.operand.size() > 2 && step.operand[2].kind == Operand::kSlot && step.operand[2].slot == slot; });
}

void ShaderCode::prepare(ShaderWork& work) const { work.registers.assign(registers_ * 4, {}); }

void ShaderCode::run(const ShaderData& data, ShaderWork& work) const {
    if (work.registers.size() != registers_ * 4) prepare(work);
    std::fill(work.registers.begin() + 128, work.registers.end(), Lanes{});
    work.dropped = {};

    // Which of the 32 a step is for, and what is still open around it.
    using Mask = uint32_t;
    static_assert(kLanes == 32);
    struct Open {
        uint16_t code;
        size_t start;
        Mask after, other;  // who goes on behind it; else: who takes it, loop: who takes it once more, switch: who takes the default
        Lanes value;
    };
    std::vector<Open> open;
    Mask on = ~0u;
    const auto leave = [&](Mask who, size_t down_to) {
        for (size_t i = down_to; i < open.size(); ++i) open[i].after &= ~who, open[i].other &= ~who;
        on &= ~who;
    };
    const auto innermost = [&](bool only_loops) {
        size_t i = open.size() - 1;
        while (open[i].code != kLoop && (only_loops || open[i].code != kSwitch)) --i;
        return i;
    };

    const auto get = [&](const Operand& from, uint32_t part, Lanes& space, bool floats) -> const Lanes& {
        part = from.parts[part];
        const Lanes* out = &space;
        switch (from.kind) {
            case Operand::kFixed: space.at.fill(from.fixed[part]); break;
            case Operand::kRegister:
                if (from.moving < 0) {
                    out = &work.registers[(from.first + from.index) * 4 + part];
                } else {
                    for (uint32_t i = 0; i < kLanes; ++i) {
                        const uint32_t index = from.index + work.registers[size_t(from.moving)].at[i];
                        space.at[i] = index < from.size ? work.registers[(from.first + index) * 4 + part].at[i] : 0;
                    }
                }
                break;
            case Operand::kNumbers: case Operand::kTable: {
                const std::span<const uint8_t> bytes = from.kind == Operand::kTable ? std::span(reinterpret_cast<const uint8_t*>(table_.data()), table_.size() * 4) : data.numbers[from.slot];
                if (from.moving < 0) space.at.fill(word_at(bytes, size_t(from.index) * 16 + part * 4));
                else for (uint32_t i = 0; i < kLanes; ++i) space.at[i] = word_at(bytes, size_t(from.index + work.registers[size_t(from.moving)].at[i]) * 16 + part * 4);
                break;
            }
            default: space.at.fill(0);
        }
        if (!from.negate && !from.positive) return *out;
        for (uint32_t i = 0; i < kLanes; ++i) {
            uint32_t bits = out->at[i];
            if (floats) space.at[i] = (from.positive ? bits & 0x7fffffff : bits) ^ (from.negate ? 0x80000000 : 0);
            else space.at[i] = from.negate ? 0 - bits : bits;
        }
        return space;
    };
    const auto put = [&](const Operand& to, uint32_t part, const Lanes& value) {
        if (to.kind != Operand::kRegister) return;
        for (uint32_t i = 0; to.moving >= 0 && i < kLanes; ++i)
            if (const uint32_t index = to.index + work.registers[size_t(to.moving)].at[i]; index < to.size && on >> i & 1) work.registers[(to.first + index) * 4 + part].at[i] = value.at[i];
        if (to.moving >= 0) return;
        Lanes& old = work.registers[(to.first + to.index) * 4 + part];
        if (on == ~0u) old = value;
        else for (uint32_t i = 0; i < kLanes; ++i) old.at[i] = on >> i & 1 ? value.at[i] : old.at[i];
    };
    const auto who = [&](const Step& step) {
        Lanes space;
        const Lanes& value = get(step.operand[0], 0, space, false);
        Mask out = 0;
        for (uint32_t i = 0; i < kLanes; ++i) out |= Mask((value.at[i] != 0) == step.if_set) << i;
        return out & on;
    };

    Lanes result[2][4], space[4];
    for (size_t now = 0; now < steps_.size(); ++now) {
        if (!work.steps) throw std::runtime_error("a program of it takes too long");
        --work.steps;
        const Step& step = steps_[now];
        const auto& at = step.operand;

        // For each number that it writes: `make` gets the same one of each value.
        const auto each = [&](bool floats, auto make) {
            const uint32_t outs = step.outs;
            const uint32_t mask = outs == 2 ? at[0].mask * (at[0].kind != Operand::kNothing) | at[1].mask * (at[1].kind != Operand::kNothing) : at[0].mask;
            for (uint32_t part = 0; part < 4; ++part)
                if (mask >> part & 1) {
                    const Lanes* value[4];
                    for (uint32_t i = outs; i < step.operand.size(); ++i) value[i - outs] = &get(at[i], part, space[i - outs], floats);
                    for (uint32_t i = 0; i < kLanes; ++i) make(value, part, i);
                }
        };
        const auto one = [&](auto make) { each(true, [&](const Lanes* const* v, uint32_t p, uint32_t i) { result[0][p].at[i] = as_bits(make(as_float(v[0]->at[i]))); }); };
        const auto two = [&](auto make) { each(true, [&](const Lanes* const* v, uint32_t p, uint32_t i) { result[0][p].at[i] = as_bits(make(as_float(v[0]->at[i]), as_float(v[1]->at[i]))); }); };
        const auto test = [&](auto make) { each(true, [&](const Lanes* const* v, uint32_t p, uint32_t i) { result[0][p].at[i] = truth(make(as_float(v[0]->at[i]), as_float(v[1]->at[i]))); }); };
        const auto whole = [&](auto make) { each(false, [&](const Lanes* const* v, uint32_t p, uint32_t i) { result[0][p].at[i] = make(v[0]->at[i]); }); };
        const auto wholes = [&](auto make) { each(false, [&](const Lanes* const* v, uint32_t p, uint32_t i) { result[0][p].at[i] = make(v[0]->at[i], v[1]->at[i]); }); };
        // Reads four numbers for each and gives those out that the slot's own order asks for.
        const auto read = [&](const Operand& slot, auto make) {
            for (uint32_t i = 0; i < kLanes; ++i)
                if (on >> i & 1) {
                    const std::array<uint32_t, 4> all = make(i);
                    for (uint32_t part = 0; part < 4; ++part) result[0][part].at[i] = all[slot.parts[part]];
                }
        };

        switch (step.code) {
            case kNop: continue;
            case kRet: leave(on, 0); break;
            case kRetC: leave(who(step), 0); break;
            case kDiscard: {
                const Mask gone = who(step);
                for (uint32_t i = 0; i < kLanes; ++i) work.dropped.at[i] |= gone >> i & 1;
                leave(gone, 0);
                break;
            }
            case kIf: {
                const Mask yes = who(step);
                open.push_back({kIf, now, on, on & ~yes, {}});
                on = yes;
                break;
            }
            case kElse: on = open.back().other; break;
            case kEndIf: on = open.back().after, open.pop_back(); break;
            case kLoop: open.push_back({kLoop, now, on, on, {}}); break;
            case kEndLoop:
                on = open.back().other;
                if (on) now = open.back().start;
                else on = open.back().after, open.pop_back();
                break;
            case kSwitch: {
                Lanes value = get(at[0], 0, space[0], false);
                Mask rest = on;
                for (uint32_t i = 0; i < kLanes; ++i)
                    if (std::ranges::contains(step.cases, value.at[i])) rest &= ~(1u << i);
                open.push_back({kSwitch, now, on, rest, value});
                on = 0;
                break;
            }
            case kCase:
                for (uint32_t i = 0; i < kLanes; ++i)
                    if (open.back().value.at[i] == at[0].fixed[0]) on |= open.back().after & 1u << i;
                break;
            case kDefault: on |= open.back().other; break;
            case kEndSwitch: on = open.back().after, open.pop_back(); break;
            case kBreak: case kBreakC: {
                const Mask gone = step.code == kBreak ? on : who(step);
                const size_t from = innermost(false);
                leave(gone, from + 1);
                open[from].other &= ~gone;
                break;
            }
            case kContinue: case kContinueC: leave(step.code == kContinue ? on : who(step), innermost(true) + 1); break;

            case kMov: one([](float a) { return a; }); break;
            case kAdd: two([](float a, float b) { return a + b; }); break;
            case kMul: two([](float a, float b) { return a * b; }); break;
            case kDiv: two([](float a, float b) { return a / b; }); break;
            case kMin: two([](float a, float b) { return a < b || b != b ? a : b; }); break;
            case kMax: two([](float a, float b) { return a >= b || b != b ? a : b; }); break;
            case kMad: each(true, [&](const Lanes* const* v, uint32_t p, uint32_t i) { result[0][p].at[i] = as_bits(as_float(v[0]->at[i]) * as_float(v[1]->at[i]) + as_float(v[2]->at[i])); }); break;
            case kMovC: {
                // Its first value is a truth, whose sign says nothing.
                each(true, [&](const Lanes* const* v, uint32_t p, uint32_t i) { result[0][p].at[i] = v[0]->at[i] ? v[1]->at[i] : v[2]->at[i]; });
                break;
            }
            case kExp: one([](float a) { return std::exp2(a); }); break;
            case kLog: one([](float a) { return std::log2(a); }); break;
            case kFrc: one([](float a) { return a - std::floor(a); }); break;
            case kRsq: one([](float a) { return 1 / std::sqrt(a); }); break;
            case kSqrt: one([](float a) { return std::sqrt(a); }); break;
            case kRcp: one([](float a) { return 1 / a; }); break;
            case kRoundNe: one([](float a) { return std::nearbyint(a); }); break;
            case kRoundNi: one([](float a) { return std::floor(a); }); break;
            case kRoundPi: one([](float a) { return std::ceil(a); }); break;
            case kRoundZ: one([](float a) { return std::trunc(a); }); break;
            // shortcut: every pixel is alone, so nothing changes from one to the next; needed by programs that fade with the slope of a value.
            case kDerivX: case kDerivY: case kDerivXCoarse: case kDerivXCoarse + 1: case kDerivXCoarse + 2: case kDerivYFine: one([](float) { return 0.f; }); break;
            case kDp2: case kDp3: case kDp4: {
                Lanes sum;
                for (uint32_t part = 0; part < step.code - kDp2 + 2u; ++part) {
                    const Lanes &a = get(at[1], part, space[0], true), &b = get(at[2], part, space[1], true);
                    for (uint32_t i = 0; i < kLanes; ++i) sum.at[i] = as_bits(as_float(sum.at[i]) + as_float(a.at[i]) * as_float(b.at[i]));
                }
                for (Lanes& to : result[0]) to = sum;
                break;
            }
            case kSinCos:
                each(true, [&](const Lanes* const* v, uint32_t p, uint32_t i) {
                    const float angle = as_float(v[0]->at[i]);
                    result[0][p].at[i] = as_bits(std::sin(angle)), result[1][p].at[i] = as_bits(std::cos(angle));
                });
                break;
            case kEq: test([](float a, float b) { return a == b; }); break;
            case kNe: test([](float a, float b) { return a != b; }); break;
            case kLt: test([](float a, float b) { return a < b; }); break;
            case kGe: test([](float a, float b) { return a >= b; }); break;

            case kFtoI: each(true, [&](const Lanes* const* v, uint32_t p, uint32_t i) { result[0][p].at[i] = uint32_t(to_int(as_float(v[0]->at[i]))); }); break;
            case kFtoU: each(true, [&](const Lanes* const* v, uint32_t p, uint32_t i) { result[0][p].at[i] = to_unsigned(as_float(v[0]->at[i])); }); break;
            case kF32toF16: each(true, [&](const Lanes* const* v, uint32_t p, uint32_t i) { result[0][p].at[i] = half_bits(as_float(v[0]->at[i])); }); break;
            case kF16toF32: whole([](uint32_t a) { return as_bits(half_float(uint16_t(a))); }); break;
            case kItoF: whole([](uint32_t a) { return as_bits(float(int32_t(a))); }); break;
            case kUtoF: whole([](uint32_t a) { return as_bits(float(a)); }); break;
            case kINeg: whole([](uint32_t a) { return 0 - a; }); break;
            case kNot: whole([](uint32_t a) { return ~a; }); break;
            case kCountBits: whole([](uint32_t a) { return uint32_t(std::popcount(a)); }); break;
            case kFirstHigh: whole([](uint32_t a) { return a ? uint32_t(std::countl_zero(a)) : ~0u; }); break;
            case kFirstLow: whole([](uint32_t a) { return a ? uint32_t(std::countr_zero(a)) : ~0u; }); break;
            case kFirstSignedHigh: whole([](uint32_t a) { a = int32_t(a) < 0 ? ~a : a; return a ? uint32_t(std::countl_zero(a)) : ~0u; }); break;
            case kBfRev:
                whole([](uint32_t a) {
                    uint32_t out = 0;
                    for (uint32_t i = 0; i < 32; ++i) out |= (a >> i & 1) << (31 - i);
                    return out;
                });
                break;
            case kAnd: wholes([](uint32_t a, uint32_t b) { return a & b; }); break;
            case kOr: wholes([](uint32_t a, uint32_t b) { return a | b; }); break;
            case kXor: wholes([](uint32_t a, uint32_t b) { return a ^ b; }); break;
            case kIAdd: wholes([](uint32_t a, uint32_t b) { return a + b; }); break;
            case kIShl: wholes([](uint32_t a, uint32_t b) { return a << (b & 31); }); break;
            case kUShr: wholes([](uint32_t a, uint32_t b) { return a >> (b & 31); }); break;
            case kIShr: wholes([](uint32_t a, uint32_t b) { return uint32_t(int32_t(a) >> (b & 31)); }); break;
            case kIEq: wholes([](uint32_t a, uint32_t b) { return truth(a == b); }); break;
            case kINe: wholes([](uint32_t a, uint32_t b) { return truth(a != b); }); break;
            case kILt: wholes([](uint32_t a, uint32_t b) { return truth(int32_t(a) < int32_t(b)); }); break;
            case kIGe: wholes([](uint32_t a, uint32_t b) { return truth(int32_t(a) >= int32_t(b)); }); break;
            case kULt: wholes([](uint32_t a, uint32_t b) { return truth(a < b); }); break;
            case kUGe: wholes([](uint32_t a, uint32_t b) { return truth(a >= b); }); break;
            case kIMin: wholes([](uint32_t a, uint32_t b) { return uint32_t(std::min(int32_t(a), int32_t(b))); }); break;
            case kIMax: wholes([](uint32_t a, uint32_t b) { return uint32_t(std::max(int32_t(a), int32_t(b))); }); break;
            case kUMin: wholes([](uint32_t a, uint32_t b) { return std::min(a, b); }); break;
            case kUMax: wholes([](uint32_t a, uint32_t b) { return std::max(a, b); }); break;
            case kIMad: case kUMad: each(false, [&](const Lanes* const* v, uint32_t p, uint32_t i) { result[0][p].at[i] = v[0]->at[i] * v[1]->at[i] + v[2]->at[i]; }); break;
            case kIMul: case kUMul:
                each(false, [&](const Lanes* const* v, uint32_t p, uint32_t i) {
                    const uint32_t a = v[0]->at[i], b = v[1]->at[i];
                    const uint64_t all = step.code == kIMul ? uint64_t(int64_t(int32_t(a)) * int32_t(b)) : uint64_t(a) * b;
                    result[0][p].at[i] = uint32_t(all >> 32), result[1][p].at[i] = uint32_t(all);
                });
                break;
            case kUDiv:
                each(false, [&](const Lanes* const* v, uint32_t p, uint32_t i) {
                    const uint32_t a = v[0]->at[i], b = v[1]->at[i];
                    result[0][p].at[i] = b ? a / b : ~0u, result[1][p].at[i] = b ? a % b : ~0u;
                });
                break;
            case kSwapC: each(true, [&](const Lanes* const* v, uint32_t p, uint32_t i) { const bool swap = v[0]->at[i]; result[0][p].at[i] = v[swap ? 2 : 1]->at[i], result[1][p].at[i] = v[swap ? 1 : 2]->at[i]; }); break;
            case kUBfe: case kIBfe:
                each(false, [&](const Lanes* const* v, uint32_t p, uint32_t i) {
                    const uint32_t width = v[0]->at[i] & 31, offset = v[1]->at[i] & 31, a = v[2]->at[i];
                    const uint32_t lost = width + offset < 32 ? 32 - width - offset : 0, top = a << lost, down = width + offset < 32 ? 32 - width : offset;
                    result[0][p].at[i] = !width ? 0 : step.code == kIBfe ? uint32_t(int32_t(top) >> down) : top >> down;
                });
                break;
            case kBfi:
                each(false, [&](const Lanes* const* v, uint32_t p, uint32_t i) {
                    const uint32_t width = v[0]->at[i] & 31, offset = v[1]->at[i] & 31, mask = ((1u << width) - 1) << offset;
                    result[0][p].at[i] = (v[2]->at[i] << offset & mask) | (v[3]->at[i] & ~mask);
                });
                break;

            case kLdRaw: case kLdStructured: {
                const bool raw = step.code == kLdRaw;
                const ShaderData::List& list = data.lists[at[raw ? 2 : 3].slot];
                const Lanes &index = get(at[1], 0, space[0], false), &offset = raw ? index : get(at[2], 0, space[1], false);
                read(at[raw ? 2 : 3], [&](uint32_t i) {
                    const size_t from = raw ? offset.at[i] : size_t(index.at[i]) * list.stride + offset.at[i];
                    std::array<uint32_t, 4> out;
                    for (size_t n = 0; n < 4; ++n) out[n] = word_at(list.bytes, from + n * 4);
                    return out;
                });
                break;
            }
            case kLd: {
                const uint32_t slot = at[2].slot;
                const ShaderData::List& list = data.lists[slot];
                const ShaderPicture* picture = data.pictures[slot];
                const Lanes &x = get(at[1], 0, space[0], false), &y = get(at[1], 1, space[1], false);
                const uint32_t size = dxgi_value_size(list.format);
                read(at[2], [&](uint32_t i) -> std::array<uint32_t, 4> {
                    if (!list.bytes.empty()) return dxgi_value(list.bytes, size_t(x.at[i]) * size, list.format);
                    if (!picture || x.at[i] >= picture->full_width || y.at[i] >= picture->full_height || picture->pixels.empty()) return {};
                    const auto& pixel = picture->pixels[size_t(uint64_t(y.at[i]) * picture->height / picture->full_height) * picture->width + size_t(uint64_t(x.at[i]) * picture->width / picture->full_width)];
                    return std::bit_cast<std::array<uint32_t, 4>>(pixel);
                });
                break;
            }
            case kSample: case kSampleL: case kSampleB: case kSampleD: {
                const Lanes &u = get(at[1], 0, space[0], true), &v = get(at[1], 1, space[1], true);
                read(at[2], [&](uint32_t i) { return std::bit_cast<std::array<uint32_t, 4>>(sampled(data.pictures[at[2].slot], u.number(i), v.number(i))); });
                break;
            }
            case kResInfo: {
                const ShaderPicture* picture = data.pictures[at[2].slot];
                const float w = picture ? float(picture->full_width) : 0, h = picture ? float(picture->full_height) : 0;
                std::array<uint32_t, 4> all{as_bits(w), as_bits(h), 0, as_bits(1)};
                if (step.info == 1) all = {as_bits(w ? 1 / w : 0), as_bits(h ? 1 / h : 0), 0, as_bits(1)};
                if (step.info == 2) all = {uint32_t(w), uint32_t(h), 0, 1};
                read(at[2], [&](uint32_t) { return all; });
                break;
            }
            case kBufInfo: {
                const ShaderData::List& list = data.lists[at[1].slot];
                const uint32_t size = list.stride ? list.stride : std::max(dxgi_value_size(list.format), 1u);
                read(at[1], [&](uint32_t) { return std::array<uint32_t, 4>{uint32_t(list.bytes.size() / size), list.stride, 0, 0}; });
                break;
            }
            default: broken();
        }
        for (uint32_t out = 0; out < step.outs; ++out)
            for (uint32_t part = 0; part < 4; ++part)
                if (at[out].mask >> part & 1) {
                    if (step.saturate)
                        for (uint32_t i = 0; i < kLanes; ++i) {
                            const float value = as_float(result[out][part].at[i]);
                            result[out][part].at[i] = as_bits(value > 0 ? value < 1 ? value : 1 : 0);
                        }
                    put(at[out], part, result[out][part]);
                }
        if (!on && open.empty()) return;
    }
}

}  // namespace rb2::modloader
