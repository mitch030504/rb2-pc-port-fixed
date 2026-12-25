// Effects of Sparking! ZERO (.szfx): for each 60th of a second what that game gave to the graphics card, with its own programs. They run here, on the
// processor, and what comes out are triangles in the game's world and pictures with the colours that the programs give.
#pragma once
#include <map>
#include <memory>
#include <string_view>

#include "effect_packs.h"
#include "shader_code.h"
#include "sz_file.h"

namespace rb2::modloader {

struct SzDraw {
    std::vector<EffectCorner> corners;  // in the game's world, seen from both sides
    int32_t picture = -1;               // -1: none
    int32_t blend = 0;                  // 0 normal, 1 add
    bool writes_depth = false, tests_depth = true;
    uint8_t edges = 0;  // the picture repeats
};

struct SzView {
    Matrix place;  // of what the game draws the effect for
    Matrix view;   // from the game's world to the camera
};

class SzEffect {
public:
    // `tune`: the text of the .tune file beside it. Throws std::runtime_error.
    explicit SzEffect(Bytes file, std::string_view tune = {});
    ~SzEffect();
    float frames() const { return float(tables_.frames.size()); }
    // `frame`: age * 60. Draw them in this order. The pictures can be others afterwards.
    std::vector<SzDraw> draw(float frame, const SzView& view);
    const PlainPicture& picture(int32_t number) const { return pictures_.at(size_t(number)).picture; }
    uint32_t version(int32_t number) const { return pictures_.at(size_t(number)).version; }  // another one when the picture changed
    const std::vector<std::string>& refused() const { return refused_; }                    // what it cannot show, for the log

private:
    struct Camera;
    struct Template;
    struct Baked;
    struct Shown {
        PlainPicture picture;
        uint32_t version = 0;
    };
    using Numbers = std::array<float, 0x4b0>;

    void prepare(const SzTables::Draw& from, Template& to);
    const ShaderCode* code(uint32_t blob, bool for_pixels);
    const ShaderPicture* shader_picture(uint32_t number);
    ShaderData data_for(const SzTables::Draw& from, const ShaderCode& code);
    int32_t plain_picture(int32_t number);
    void refuse(const std::string& why);
    Numbers numbers_for(const Matrix& world, const Camera& camera, float frame) const;
    void add(const SzTables::Now& now, const Camera& camera, const Numbers& numbers, std::vector<SzDraw>& out);
    void bake(const Template& what, const ShaderData& data, Baked& to, std::span<const std::array<float, 3>> inputs);

    Bytes file_;
    SzTables tables_;
    float scale_ = 1, exposure_ = 1, gamma_ = 2.2f, erase_ = 1, erase_margin_ = 3, dim_ = 0.55f, dim_start_ = 500, dim_end_ = 592, dim_ramp_ = 8;
    std::array<float, 3> erase_colour_{}, dim_colour_{0.01f, 0.03f, 0.12f};
    std::map<uint32_t, std::unique_ptr<ShaderCode>> codes_;
    std::map<uint32_t, std::unique_ptr<ShaderPicture>> shader_pictures_;
    std::map<int32_t, int32_t> plain_pictures_;
    std::vector<Template> templates_;
    std::vector<Shown> pictures_;
    std::vector<std::string> refused_;
    ShaderWork work_;
    size_t corners_ = 0, code_ = 0;
    uint32_t turn_ = 0, stale_ = 0, wait_ = 0, again_ = 0, first_ = 0;
};

}  // namespace rb2::modloader
