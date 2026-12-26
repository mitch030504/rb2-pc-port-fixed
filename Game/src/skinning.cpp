// The bodies follow their bones: every vertex of every fighter in every tick. The game calls two small functions for each vertex, which as translated code
// keep every step in memory. This is the same sum, in the same order, so the result is the same to the last bit.
#include "skinning.h"

#include <immintrin.h>

#include <array>

#include "hook.h"

namespace {

__m128i turned(__m128i four) { return _mm_shuffle_epi8(four, _mm_setr_epi8(3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12)); }
__m128 load(const uint8_t* base, uint32_t at) { return _mm_castsi128_ps(turned(_mm_load_si128(reinterpret_cast<const __m128i*>(base + (at & ~15u))))); }

struct Bodies {
    uint8_t* base;
    uint32_t to, from, weights, bones, count, step;  // step: from one vertex's weights to the next one's. Their bones are named 16 bytes behind them.
};

// `Vectors` of a vertex (its place, normal, ...) follow `Bones` bones.
template <uint32_t Vectors, uint32_t Bones>
void follow(const Bodies& all) {
    uint32_t to = all.to, from = all.from, weights = all.weights;
    const Memory memory{all.base};
    for (uint32_t i = 0; i < all.count; ++i, to += Vectors * 16, from += Vectors * 16, weights += all.step) {
        __m128 rows[Bones][4], weight[Bones];
        const __m128 four = load(all.base, weights);
        weight[0] = _mm_shuffle_ps(four, four, 0x00);
        if constexpr (Bones > 1) weight[1] = _mm_shuffle_ps(four, four, 0x55);
        if constexpr (Bones > 2) weight[2] = _mm_shuffle_ps(four, four, 0xAA);
        if constexpr (Bones > 3) weight[3] = _mm_shuffle_ps(four, four, 0xFF);
        for (uint32_t bone = 0; bone < Bones; ++bone)
            for (uint32_t row = 0, at = all.bones + memory.get(weights + 16 + bone * 4) * 64; row < 4; ++row) rows[bone][row] = load(all.base, at + row * 16);
        for (uint32_t vector = 0; vector < Vectors; ++vector) {
            const __m128 v = load(all.base, from + vector * 16), x = _mm_shuffle_ps(v, v, 0x00), y = _mm_shuffle_ps(v, v, 0x55), z = _mm_shuffle_ps(v, v, 0xAA), w = _mm_shuffle_ps(v, v, 0xFF);
            __m128 sum;
            for (uint32_t bone = 0; bone < Bones; ++bone) {
                __m128 moved = _mm_mul_ps(rows[bone][0], x);
                moved = _mm_add_ps(_mm_mul_ps(rows[bone][1], y), moved);
                moved = _mm_add_ps(_mm_mul_ps(rows[bone][2], z), moved);
                moved = _mm_add_ps(_mm_mul_ps(rows[bone][3], w), moved);
                moved = _mm_mul_ps(moved, weight[bone]);
                sum = bone ? _mm_add_ps(moved, sum) : moved;
            }
            _mm_store_si128(reinterpret_cast<__m128i*>(all.base + ((to + vector * 16) & ~15u)), turned(_mm_castps_si128(sum)));
        }
    }
}

template <uint32_t Vectors>
constexpr std::array<void (*)(const Bodies&), 4> kByBones{follow<Vectors, 1>, follow<Vectors, 2>, follow<Vectors, 3>, follow<Vectors, 4>};
constexpr std::array kByVectors{kByBones<1>, kByBones<2>, kByBones<3>, kByBones<4>, kByBones<5>, kByBones<6>};

// (to, from, weights, bones, how many, vectors, bones of each, step in vectors)
extern Hook follow_bones;
void FollowBones(PPCContext& __restrict ctx, uint8_t* base) {
    const uint32_t vectors = ctx.r8.u32 - 1, bones = ctx.r9.u32 - 1;
    if (vectors >= kByVectors.size() || bones >= kByVectors[0].size() || ctx.r7.s32 <= 0) return follow_bones.game(ctx, base);
    ctx.fpscr.SetFlushMode(ctx.vscr.nj);
    kByVectors[vectors][bones]({base, ctx.r3.u32, ctx.r4.u32, ctx.r5.u32, ctx.r6.u32, ctx.r7.u32, ctx.r10.u32 & ~15u});
}
Hook follow_bones{0x823E99F0, FollowBones};

Hook* const all[] = {&follow_bones};

}  // namespace

std::span<Hook* const> SkinningHooks() { return all; }
