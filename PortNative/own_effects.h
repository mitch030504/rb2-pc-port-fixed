// Effects of this port's original (.xv2fx): particles and small models that a mod plays instead of one of the game's effects. What is drawn comes out
// in the game's own space, so the caller needs no matrix but that of its camera.
#pragma once
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "effect_packs.h"
#include "other_model.h"

namespace rb2::modloader {

struct EffectImage {
    int32_t format;  // DXGI_FORMAT
    uint32_t width, height;
    Bytes data;
};

// Triangles that are drawn together.
struct EffectDraw {
    std::vector<EffectCorner> corners;
    int32_t image;  // -1: none, then there is nothing to draw
    int32_t blend;  // 0 normal, 1 add, 2 take away
    bool writes_depth, tests_depth;
    uint8_t edges;  // as Xv2FxCommand::samplers
};

class OwnEffect {
public:
    explicit OwnEffect(std::span<const uint8_t> file);  // throws std::runtime_error
    uint32_t number() const;                            // the game's effects ask for a file by this, not by its name
    size_t parts() const;
    std::span<const EffectImage> images() const;

private:
    friend class OwnEffectRun;
    struct File;
    std::shared_ptr<const File> file_;
};

// One part of a file that is playing.
class OwnEffectRun {
public:
    OwnEffectRun(const OwnEffect& effect, uint32_t part, uint32_t seed);  // throws std::out_of_range without such a part
    OwnEffectRun(OwnEffectRun&&) noexcept;
    OwnEffectRun& operator=(OwnEffectRun&&) noexcept;
    ~OwnEffectRun();
    void step(float age, const Matrix& placement);  // plays on until it is `age` frames (1/60 s) old
    std::vector<EffectDraw> draw(const Matrix& view) const;

private:
    struct State;
    std::unique_ptr<State> state_;
};

}  // namespace rb2::modloader
