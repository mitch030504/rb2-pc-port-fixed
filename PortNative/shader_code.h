// Runs the programs that graphics cards for Direct3D 11 take (DXBC, shader model 5), 32 vertices or pixels at a time.
// They come with mods, so nothing in them is trusted: what is not known here is refused, and what a program asks for outside of its data is 0.
#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace rb2::modloader {

constexpr uint32_t kLanes = 32;
struct alignas(32) Lanes {  // one number of each vertex or pixel, as bits
    std::array<uint32_t, kLanes> at{};
    float number(uint32_t lane) const;
    void set(uint32_t lane, float value);
    void fill(float value);
};

struct ShaderPicture {
    uint32_t width = 0, height = 0, full_width = 0, full_height = 0;  // of `pixels`, and what the program is told
    std::vector<std::array<float, 4>> pixels;
};

struct ShaderData {  // what a program can read, by number
    struct List {
        std::span<const uint8_t> bytes;
        uint32_t stride = 0, format = 0;  // stride 0: single values of a DXGI format
    };
    std::array<std::span<const uint8_t>, 6> numbers;
    std::array<List, 16> lists;
    std::array<const ShaderPicture*, 16> pictures{};
};

struct ShaderWork {
    std::vector<Lanes> registers;  // 32 for inputs, 32 for outputs, then the program's own, 4 numbers each
    Lanes dropped;                 // pixels that it does not draw
    uint32_t steps = 0;            // that may still be done: a program that needs more throws
    Lanes& in(uint32_t place, uint32_t part) { return registers[place * 4 + part]; }
    Lanes& out(uint32_t place, uint32_t part) { return registers[(32 + place) * 4 + part]; }
};

class ShaderCode {
public:
    struct Value {  // an input or output
        std::string name;
        uint32_t index, place;
        uint8_t mask;
    };
    explicit ShaderCode(std::span<const uint8_t> dxbc);  // throws std::runtime_error
    std::vector<Value> inputs, outputs;
    bool for_pixels = false;

    static const Value* find(std::span<const Value> in, std::string_view name, uint32_t index);
    // Which rows of the numbers `slot` it reads.
    std::vector<uint32_t> rows_read(uint32_t slot) const;
    bool uses_picture(uint32_t slot) const;
    void prepare(ShaderWork& work) const;  // once, before the inputs are set
    void run(const ShaderData& data, ShaderWork& work) const;  // keeps the inputs. Throws std::runtime_error

private:
    struct Operand {
        enum Kind : uint8_t { kNothing, kRegister, kFixed, kNumbers, kTable, kSlot } kind = kNothing;
        bool negate = false, positive = false;
        uint8_t mask = 0;
        std::array<uint8_t, 4> parts{};
        uint32_t slot = 0, index = 0, first = 0, size = 0;  // registers: `index` counts from `first`
        int32_t moving = -1;                                // the number in a register that is added to `index`
        std::array<uint32_t, 4> fixed{};
    };
    struct Step {
        uint16_t code;
        uint8_t outs;  // how many of its operands it writes to
        bool saturate, if_set;
        uint32_t info = 0;           // for resinfo: how to give the numbers
        std::vector<uint32_t> cases;  // of a switch
        std::vector<Operand> operand;
    };
    struct Reader;
    void read_code(std::span<const uint8_t> bytes);

    std::vector<Step> steps_;
    std::vector<uint32_t> table_;
    uint32_t registers_ = 64;
};

// One value of a DXGI format as a program gets it, 0 0 0 1 where there is none; and its size, 0 for a format that is not known.
std::array<uint32_t, 4> dxgi_value(std::span<const uint8_t> bytes, size_t at, uint32_t format);
uint32_t dxgi_value_size(uint32_t format);

}  // namespace rb2::modloader
