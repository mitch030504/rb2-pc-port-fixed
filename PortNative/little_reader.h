// Reads the little-endian files of the original's converters. They come with mods, so nothing in them is trusted.
#pragma once
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <string>

#include "packed_file.h"

namespace rb2::modloader {

class LittleReader {
public:
    explicit LittleReader(const Bytes& data) : data_(data) {}
    size_t left() const { return data_.size() - at_; }
    template <typename T>
    T take() {
        T value;
        std::memcpy(&value, bytes(sizeof value), sizeof value);
        return value;
    }
    float number() {
        const float value = take<float>();
        if (!std::isfinite(value)) throw std::runtime_error("it has a number that is none");
        return value;
    }
    // How many things follow that take at least `size` bytes each.
    uint32_t count(uint32_t most, size_t size) {
        const uint32_t value = take<uint32_t>();
        if (value > most || value > left() / size) throw std::runtime_error("it says that it has " + std::to_string(value) + " parts of a kind, which cannot be");
        return value;
    }
    const uint8_t* bytes(size_t size) {
        if (size > left()) throw std::runtime_error("it ends too early");
        at_ += size;
        return data_.data() + at_ - size;
    }
    std::string text(size_t size) { return {reinterpret_cast<const char*>(bytes(size)), size}; }

private:
    const Bytes& data_;
    size_t at_ = 0;
};

}  // namespace rb2::modloader
