// Checks shader_code and sz_effect with a file made here. The programs in it are the ones below, compiled with vkd3d's D3DCompile (vs_5_0, ps_5_0):
/*
cbuffer View : register(b0) { row_major float4x4 clip; float4 view[296]; };
cbuffer Own : register(b1) { float4 own; };
struct Particle { float3 at; float size; float4 colour, extra; };
StructuredBuffer<Particle> particles : register(t0);
Texture2D map : register(t0); Texture2D depth : register(t1); SamplerState smooth : register(s0);

void sprite_vs(uint v : SV_VertexID, uint i : SV_InstanceID, out float4 uv : TEXCOORD0, out float4 colour : COLOR0, out float4 extra : TEXCOORD1, out float4 at : SV_Position) {
    Particle p = particles[i];
    float2 c = float2(v & 1, v >> 1);
    uv = float4(c, c * 0.5 + p.extra.xy), colour = p.colour, extra = p.extra;
    at = mul(float4(p.at + (view[64].xyz * (c.x - 0.5) + view[63].xyz * (c.y - 0.5)) * p.size, 1), clip);
}
float4 sprite_ps(float4 uv : TEXCOORD0, float4 colour : COLOR0, float4 extra : TEXCOORD1, float4 at : SV_Position) : SV_Target {
    float4 m = map.Sample(smooth, uv.xy + float2(view[139].x * own.x, 0));
    float far = 1 / (depth.SampleLevel(smooth, uv.xy, 0).x * view[67].z - view[67].w);
    if (m.a < own.z) discard;
    return float4(m.rgb * colour.rgb * extra.z, m.a * colour.a * saturate((far - at.w) / own.y));
}
void mesh_vs(float3 at : ATTRIBUTE0, float2 uv : ATTRIBUTE1, float4 colour : ATTRIBUTE2, float4 offset : ATTRIBUTE3, out float2 out_uv : TEXCOORD0, out float4 out_colour : COLOR0, out float4 place : SV_Position) {
    out_uv = uv, out_colour = colour, place = mul(float4(at + offset.xyz, 1), clip);
}
float4 plain_ps(float2 uv : TEXCOORD0, float4 colour : COLOR0) : SV_Target { return float4(colour.rgb * uv.x, colour.a * uv.y); }

Buffer<float4> numbers : register(t1);
ByteAddressBuffer raw : register(t2);
static const float4 table[4] = { {1, 2, 3, 4}, {5, 6, 7, 8}, {9, 10, 11, 12}, {13, 14, 15, 16} };
// One of everything.
void all_vs(uint v : SV_VertexID, out float4 a : A0, out float4 b : A1, out float4 c : A2, out float4 d : A3, out uint4 e : A4, out uint4 f : A5, out float4 g : A6, out float4 at : SV_Position) {
    float x = v * 0.37 - 3;
    a = float4(sin(x), cos(x), exp2(x), log2(abs(x) + 1));
    b = float4(sqrt(abs(x)), rsqrt(abs(x) + 1), frac(x), saturate(x));
    c = float4(floor(x), ceil(x), round(x), trunc(x));
    d = float4(min(x, 1), max(x, -1), x > 0 ? x * 2 : -x, dot(float3(x, 1, 2), float3(x, x, 3)));
    e = uint4((v << 3) ^ 5, (v * 7) % 5, (v - 9) >> 2, (uint)(asint(v - 9) >> 1));
    f = uint4(countbits(v), f32tof16(x), firstbithigh(v + 1), (uint)(int)x);
    float sum = 0;
    for (uint i = 0; i < v; ++i) { if (i == 5) continue; if (i > 12) break; sum += table[i & 3][i % 4]; }
    switch (v % 4) { case 0: sum += 100; break; case 1: case 2: sum += 400; break; default: sum = -sum; break; }
    float own_table[3]; own_table[0] = x; own_table[1] = 7; own_table[2] = 9; own_table[v % 3] += 1;
    g = float4(sum, own_table[(v + 1) % 3], numbers[v % 5].y, asfloat(raw.Load(v * 4)));
    at = view[v % 8] + f16tof32(0x3c00);
}
*/
#undef NDEBUG
#include <cassert>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <stdexcept>

#include "sz_effect.h"

using namespace rb2::modloader;

namespace {

const uint32_t kSpriteVs[] = {
    0x43425844, 0, 0, 0, 0, 1, 0x660, 3, 0x2c, 0x88, 0x124, 0x4e475349, 0x54, 2, 8, 0x38, 0, 6, 1, 0, 0x101, 0x44, 0, 8, 1, 1, 0x101, 0x565f5653, 0x65747265, 0x444978, 0x495f5653, 0x6174736e, 0x4965636e, 0xabab0044, 0x4e47534f, 0x94, 4, 8,
    0x68, 0, 0, 3, 0, 0xf, 0x74, 0, 0, 3, 1, 0xf, 0x7c, 1, 0, 3, 2, 0xf, 0x88, 0, 1, 3, 3, 0xf, 0x43584554, 0x44524f4f, 0xababab00, 0x4f4c4f43, 0xabab0052, 0x43584554, 0x44524f4f, 0xababab00, 0x505f5653, 0x7469736f, 0x6e6f69, 0x52444853,
    0x534, 0x10050, 0x14d, 0x4000059, 0x208e46, 0, 0x12c, 0x40000a2, 0x107001, 0, 0x30, 0x4000060, 0x101012, 0, 6, 0x4000060, 0x101012, 1, 8, 0x3000065, 0x1020f2, 0, 0x3000065, 0x1020f2, 1, 0x3000065, 0x1020f2, 2, 0x4000067, 0x1020f2, 3, 1,
    0x2000068, 6, 0x5000036, 0x100012, 0, 0x101006, 1, 0x5000036, 0x100022, 0, 0x4001, 0, 0x5000036, 0x100032, 0, 0x100046, 0, 0x90000a7, 0x100072, 1, 0x100406, 0, 0x4001, 0, 0x107246, 0, 0x5000036, 0x100012, 2, 0x100006, 1, 0x5000036,
    0x100022, 2, 0x100556, 1, 0x5000036, 0x100042, 2, 0x100aa6, 1, 0x90000a7, 0x100042, 0, 0x100406, 0, 0x4001, 0xc, 0x107006, 0, 0x90000a7, 0x1000f2, 1, 0x100406, 0, 0x4001, 0x10, 0x107e46, 0, 0x5000036, 0x100012, 3, 0x100006, 1,
    0x5000036, 0x100022, 3, 0x100556, 1, 0x5000036, 0x100042, 3, 0x100aa6, 1, 0x5000036, 0x100082, 3, 0x100ff6, 1, 0x90000a7, 0x1000f2, 1, 0x100406, 0, 0x4001, 0x20, 0x107e46, 0, 0x5000036, 0x100012, 4, 0x100006, 1, 0x5000036, 0x100022, 4,
    0x100556, 1, 0x5000036, 0x100042, 4, 0x100aa6, 1, 0x5000036, 0x100082, 4, 0x100ff6, 1, 0x7000001, 0x100012, 0, 0x101006, 0, 0x4001, 1, 0x7000055, 0x100022, 0, 0x101006, 0, 0x4001, 1, 0x5000056, 0x100012, 0, 0x100006, 0, 0x5000056,
    0x100022, 0, 0x100556, 0, 0x5000036, 0x100012, 1, 0x100006, 0, 0x5000036, 0x100022, 1, 0x100556, 0, 0x5000036, 0x100032, 1, 0x100046, 1, 0xa000038, 0x100032, 1, 0x100046, 1, 0x4002, 0x3f000000, 0x3f000000, 0, 0, 0x5000036, 0x1000f2, 5,
    0x100e46, 4, 0x7000000, 0x100032, 1, 0x100046, 1, 0x100046, 5, 0x5000036, 0x100012, 5, 0x100006, 0, 0x5000036, 0x100022, 5, 0x100556, 0, 0x5000036, 0x1000c2, 5, 0x100406, 1, 0x5000036, 0x1020f2, 0, 0x100e46, 5, 0x5000036, 0x1020f2, 1,
    0x100e46, 3, 0x5000036, 0x1020f2, 2, 0x100e46, 4, 0x5000036, 0x100072, 1, 0x100246, 2, 0x7000000, 0x100012, 0, 0x100006, 0, 0x4001, 0xbf000000, 0x8000038, 0x100072, 2, 0x208246, 0, 0x44, 0x100006, 0, 0x7000000, 0x100012, 0, 0x100556, 0,
    0x4001, 0xbf000000, 0x8000038, 0x1000b2, 0, 0x208846, 0, 0x43, 0x100006, 0, 0x7000000, 0x1000b2, 0, 0x100846, 2, 0x100c46, 0, 0x7000038, 0x100072, 0, 0x100346, 0, 0x100aa6, 0, 0x7000000, 0x100072, 0, 0x100246, 1, 0x100246, 0, 0x8000038,
    0x1000f2, 1, 0x100006, 0, 0x208e46, 0, 0, 0x8000038, 0x1000f2, 2, 0x100556, 0, 0x208e46, 0, 1, 0x7000000, 0x1000f2, 1, 0x100e46, 1, 0x100e46, 2, 0x8000038, 0x1000f2, 0, 0x100aa6, 0, 0x208e46, 0, 2, 0x7000000, 0x1000f2, 0, 0x100e46, 1,
    0x100e46, 0, 0x8000000, 0x1020f2, 3, 0x100e46, 0, 0x208e46, 0, 3, 0x100003e,
};
const uint32_t kSpritePs[] = {
    0x43425844, 0, 0, 0, 0, 1, 0x3fc, 3, 0x2c, 0xc8, 0xfc, 0x4e475349, 0x94, 4, 8, 0x68, 0, 0, 3, 0, 0xf0f, 0x74, 0, 0, 3, 1, 0xf0f, 0x7c, 1, 0, 3, 2, 0xf0f, 0x88, 0, 1, 3, 3, 0xf0f, 0x43584554, 0x44524f4f, 0xababab00, 0x4f4c4f43,
    0xabab0052, 0x43584554, 0x44524f4f, 0xababab00, 0x505f5653, 0x7469736f, 0x6e6f69, 0x4e47534f, 0x2c, 1, 8, 0x20, 0, 0, 3, 0, 0xf, 0x545f5653, 0x65677261, 0xabab0074, 0x52444853, 0x2f8, 0x50, 0xbe, 0x4000059, 0x208e46, 0, 0x12c,
    0x4000059, 0x208e46, 1, 1, 0x300005a, 0x106000, 0, 0x4001858, 0x107001, 0, 0x5555, 0x4001858, 0x107001, 1, 0x5555, 0x3000065, 0x1020f2, 0, 0x3001062, 0x1010f2, 0, 0x3001062, 0x1010f2, 1, 0x3001062, 0x1010f2, 2, 0x4001064, 0x1010f2, 3,
    1, 0x2000068, 2, 0x9000038, 0x100012, 0, 0x208006, 0, 0x8f, 0x208006, 1, 0, 0x5000036, 0x100012, 0, 0x100006, 0, 0x5000036, 0x100022, 0, 0x4001, 0, 0x5000036, 0x100032, 0, 0x100046, 0, 0x7000000, 0x100032, 0, 0x101046, 0, 0x100046, 0,
    0x9000045, 0x1000f2, 0, 0x100046, 0, 0x107e46, 0, 0x106000, 0, 0xb000048, 0x1000f2, 1, 0x101046, 0, 0x107e46, 1, 0x106000, 0, 0x4001, 0, 0x8000038, 0x100012, 1, 0x100006, 1, 0x208aa6, 0, 0x47, 0x9000000, 0x100012, 1, 0x100006, 1,
    0x80208ff6, 0x41, 0, 0x47, 0x700000e, 0x100012, 1, 0x4001, 0x3f800000, 0x100006, 1, 0x8000031, 0x100022, 1, 0x100ff6, 0, 0x208aa6, 1, 0, 0x304000d, 0x100556, 1, 0x7000038, 0x1000e2, 1, 0x100906, 0, 0x101906, 1, 0x7000038, 0x1000e2, 1,
    0x100e46, 1, 0x101aa6, 2, 0x7000038, 0x100012, 0, 0x100ff6, 0, 0x101ff6, 1, 0x8000000, 0x100022, 0, 0x100006, 1, 0x80101ff6, 0x41, 3, 0x800000e, 0x100022, 0, 0x100556, 0, 0x208556, 1, 0, 0x5002036, 0x100022, 0, 0x100556, 0, 0x7000038,
    0x100012, 0, 0x100006, 0, 0x100556, 0, 0x5000036, 0x100072, 1, 0x100796, 1, 0x5000036, 0x100082, 1, 0x100006, 0, 0x5000036, 0x1020f2, 0, 0x100e46, 1, 0x100003e,
};
const uint32_t kMeshVs[] = {
    0x43425844, 0, 0, 0, 0, 1, 0x2c4, 3, 0x2c, 0xcc, 0x144, 0x4e475349, 0x98, 4, 8, 0x68, 0, 0, 3, 0, 0x707, 0x74, 1, 0, 3, 1, 0x303, 0x80, 2, 0, 3, 2, 0xf0f, 0x8c, 3, 0, 3, 3, 0xf0f, 0x52545441, 0x54554249, 0xabab0045, 0x52545441,
    0x54554249, 0xabab0045, 0x52545441, 0x54554249, 0xabab0045, 0x52545441, 0x54554249, 0xabab0045, 0x4e47534f, 0x70, 3, 8, 0x50, 0, 0, 3, 0, 0xc03, 0x5c, 0, 0, 3, 1, 0xf, 0x64, 0, 1, 3, 2, 0xf, 0x43584554, 0x44524f4f, 0xababab00,
    0x4f4c4f43, 0xabab0052, 0x505f5653, 0x7469736f, 0x6e6f69, 0x52444853, 0x178, 0x10050, 0x5e, 0x2000068, 3, 0x4000059, 0x208e46, 0, 0x12c, 0x300005f, 0x101072, 0, 0x300005f, 0x101032, 1, 0x300005f, 0x1010f2, 2, 0x300005f, 0x1010f2, 3,
    0x3000065, 0x102032, 0, 0x3000065, 0x1020f2, 1, 0x4000067, 0x1020f2, 2, 1, 0x7000000, 0x100072, 0, 0x101246, 0, 0x101246, 3, 0x8000038, 0x1000f2, 1, 0x100006, 0, 0x208e46, 0, 0, 0x8000038, 0x1000f2, 2, 0x100556, 0, 0x208e46, 0, 1,
    0x7000000, 0x1000f2, 1, 0x100e46, 1, 0x100e46, 2, 0x8000038, 0x1000f2, 0, 0x100aa6, 0, 0x208e46, 0, 2, 0x7000000, 0x1000f2, 0, 0x100e46, 1, 0x100e46, 0, 0x8000000, 0x1020f2, 2, 0x100e46, 0, 0x208e46, 0, 3, 0x5000036, 0x102032, 0,
    0x101046, 1, 0x5000036, 0x1020f2, 1, 0x101e46, 2, 0x100003e,
};
const uint32_t kPlainPs[] = {
    0x43425844, 0, 0, 0, 0, 1, 0x108, 3, 0x2c, 0x80, 0xb4, 0x4e475349, 0x4c, 2, 8, 0x38, 0, 0, 3, 0, 0x303, 0x44, 0, 0, 3, 1, 0xf0f, 0x43584554, 0x44524f4f, 0xababab00, 0x4f4c4f43, 0xabab0052, 0x4e47534f, 0x2c, 1, 8, 0x20, 0, 0, 3, 0, 0xf,
    0x545f5653, 0x65677261, 0xabab0074, 0x52444853, 0x4c, 0x50, 0x13, 0x3000065, 0x1020f2, 0, 0x3001062, 0x101032, 0, 0x3001062, 0x1010f2, 1, 0x7000038, 0x1020f2, 0, 0x101e46, 1, 0x101406, 0, 0x100003e,
};
const uint32_t kAllVs[] = {
    0x43425844, 0, 0, 0, 0, 1, 0x10ac, 3, 0x2c, 0x60, 0x158, 0x4e475349, 0x2c, 1, 8, 0x20, 0, 6, 1, 0, 0x101, 0x565f5653, 0x65747265, 0x444978, 0x4e47534f, 0xf0, 8, 8, 0xc8, 0, 0, 3, 0, 0xf, 0xcc, 1, 0, 3, 1, 0xf, 0xd0, 2, 0, 3, 2, 0xf,
    0xd4, 3, 0, 3, 3, 0xf, 0xd8, 4, 0, 1, 4, 0xf, 0xdc, 5, 0, 1, 5, 0xf, 0xe0, 6, 0, 3, 6, 0xf, 0xe4, 0, 1, 3, 7, 0xf, 0xabab0041, 0xabab0041, 0xabab0041, 0xabab0041, 0xabab0041, 0xabab0041, 0xabab0041, 0x505f5653, 0x7469736f, 0x6e6f69,
    0x52444853, 0xf4c, 0x10050, 0x3d3, 0x4000059, 0x208e46, 0, 0x12c, 0x4000858, 0x107001, 1, 0x5555, 0x30000a1, 0x107001, 2, 0x4000060, 0x101012, 0, 6, 0x3000065, 0x1020f2, 0, 0x3000065, 0x1020f2, 1, 0x3000065, 0x1020f2, 2, 0x3000065,
    0x1020f2, 3, 0x3000065, 0x1020f2, 4, 0x3000065, 0x1020f2, 5, 0x3000065, 0x1020f2, 6, 0x4000067, 0x1020f2, 7, 1, 0x2000068, 4, 0x4000069, 0, 4, 4, 0x4000069, 1, 3, 4, 0x6000036, 0x203012, 0, 0, 0x4001, 0x3f800000, 0x6000036, 0x203022, 0,
    0, 0x4001, 0x40000000, 0x6000036, 0x203042, 0, 0, 0x4001, 0x40400000, 0x6000036, 0x203082, 0, 0, 0x4001, 0x40800000, 0x6000036, 0x203012, 0, 1, 0x4001, 0x40a00000, 0x6000036, 0x203022, 0, 1, 0x4001, 0x40c00000, 0x6000036, 0x203042, 0,
    1, 0x4001, 0x40e00000, 0x6000036, 0x203082, 0, 1, 0x4001, 0x41000000, 0x6000036, 0x203012, 0, 2, 0x4001, 0x41100000, 0x6000036, 0x203022, 0, 2, 0x4001, 0x41200000, 0x6000036, 0x203042, 0, 2, 0x4001, 0x41300000, 0x6000036, 0x203082, 0,
    2, 0x4001, 0x41400000, 0x6000036, 0x203012, 0, 3, 0x4001, 0x41500000, 0x6000036, 0x203022, 0, 3, 0x4001, 0x41600000, 0x6000036, 0x203042, 0, 3, 0x4001, 0x41700000, 0x6000036, 0x203082, 0, 3, 0x4001, 0x41800000, 0x5000056, 0x100012, 0,
    0x101006, 0, 0x7000038, 0x100012, 0, 0x100006, 0, 0x4001, 0x3ebd70a4, 0x7000000, 0x100012, 0, 0x100006, 0, 0x4001, 0xc0400000, 0x600004d, 0x100012, 1, 0xd000, 0x100006, 0, 0x600004d, 0xd000, 0x100012, 2, 0x100006, 0, 0x5000019,
    0x100022, 0, 0x100006, 0, 0xb000000, 0x1000c2, 0, 0x80100006, 0x81, 0, 0x4002, 0x3f800000, 0x3f800000, 0x3f800000, 0x3f800000, 0x500002f, 0x100022, 1, 0x100aa6, 0, 0x5000036, 0x100012, 3, 0x100006, 1, 0x5000036, 0x100022, 3, 0x100006,
    2, 0x5000036, 0x100042, 3, 0x100556, 0, 0x5000036, 0x100082, 3, 0x100556, 1, 0x5000036, 0x1020f2, 0, 0x100e46, 3, 0x600004b, 0x100022, 0, 0x80100006, 0x81, 0, 0x5000044, 0x100042, 0, 0x100ff6, 0, 0x500001a, 0x100082, 0, 0x100006, 0,
    0x5002036, 0x100012, 1, 0x100006, 0, 0x5000036, 0x100012, 2, 0x100556, 0, 0x5000036, 0x100022, 2, 0x100aa6, 0, 0x5000036, 0x100042, 2, 0x100ff6, 0, 0x5000036, 0x100082, 2, 0x100006, 1, 0x5000036, 0x1020f2, 1, 0x100e46, 2, 0x5000041,
    0x100022, 0, 0x100006, 0, 0x5000042, 0x100042, 0, 0x100006, 0, 0x5000040, 0x100082, 0, 0x100006, 0, 0x5000043, 0x100012, 1, 0x100006, 0, 0x5000036, 0x100012, 2, 0x100556, 0, 0x5000036, 0x100022, 2, 0x100aa6, 0, 0x5000036, 0x100042, 2,
    0x100ff6, 0, 0x5000036, 0x100082, 2, 0x100006, 1, 0x5000036, 0x1020f2, 2, 0x100e46, 2, 0x7000033, 0x100022, 0, 0x100006, 0, 0x4001, 0x3f800000, 0x7000034, 0x100042, 0, 0x100006, 0, 0x4001, 0xbf800000, 0x7000031, 0x100082, 0, 0x4001, 0,
    0x100006, 0, 0x7000038, 0x100012, 1, 0x100006, 0, 0x4001, 0x40000000, 0xa000037, 0x100082, 0, 0x100ff6, 0, 0x100006, 1, 0x80100006, 0x41, 0, 0x5000036, 0x100012, 1, 0x100006, 0, 0x5000036, 0x100022, 1, 0x4001, 0x3f800000, 0x5000036,
    0x100042, 1, 0x4001, 0x40000000, 0x5000036, 0x100072, 1, 0x100246, 1, 0x5000036, 0x100032, 2, 0x100006, 0, 0x5000036, 0x100042, 2, 0x4001, 0x40400000, 0x5000036, 0x100072, 2, 0x100246, 2, 0x7000010, 0x100012, 1, 0x100246, 1, 0x100246,
    2, 0x5000036, 0x100012, 2, 0x100556, 0, 0x5000036, 0x100022, 2, 0x100aa6, 0, 0x5000036, 0x100042, 2, 0x100ff6, 0, 0x5000036, 0x100082, 2, 0x100006, 1, 0x5000036, 0x1020f2, 3, 0x100e46, 2, 0x7000029, 0x100022, 0, 0x101006, 0, 0x4001, 3,
    0x7000057, 0x100022, 0, 0x100556, 0, 0x4001, 5, 0x8000026, 0xd000, 0x100012, 1, 0x101006, 0, 0x4001, 7, 0x800004e, 0xd000, 0x100012, 1, 0x100006, 1, 0x4001, 5, 0xa00001e, 0x1000c2, 0, 0x101006, 0, 0x4002, 0xfffffff7, 0xfffffff7,
    0xfffffff7, 0xfffffff7, 0x7000055, 0x100022, 1, 0x100aa6, 0, 0x4001, 2, 0x700002a, 0x100042, 0, 0x100ff6, 0, 0x4001, 1, 0x5000036, 0x100012, 2, 0x100556, 0, 0x5000036, 0x100022, 2, 0x100006, 1, 0x5000036, 0x100042, 2, 0x100556, 1,
    0x5000036, 0x100082, 2, 0x100aa6, 0, 0x5000036, 0x1020f2, 4, 0x100e46, 2, 0x5000086, 0x100022, 0, 0x101006, 0, 0x5000082, 0x100042, 0, 0x100006, 0, 0xa00001e, 0x100032, 1, 0x101006, 0, 0x4002, 1, 1, 0, 0, 0x5000087, 0x100082, 0,
    0x100006, 1, 0x7000057, 0x100042, 1, 0x100ff6, 0, 0x4001, 0x1f, 0x7000020, 0x100082, 0, 0x100ff6, 0, 0x4001, 0xffffffff, 0x9000037, 0x100082, 0, 0x100ff6, 0, 0x4001, 0xffffffff, 0x100aa6, 1, 0x500001b, 0x100042, 1, 0x100006, 0,
    0x5000036, 0x100012, 2, 0x100556, 0, 0x5000036, 0x100022, 2, 0x100aa6, 0, 0x5000036, 0x100042, 2, 0x100ff6, 0, 0x5000036, 0x100082, 2, 0x100aa6, 1, 0x5000036, 0x1020f2, 5, 0x100e46, 2, 0x5000036, 0x100022, 0, 0x4001, 0, 0x5000036,
    0x100042, 0, 0x4001, 0, 0x1000030, 0x5000036, 0x100082, 0, 0x100aa6, 0, 0x7000050, 0x100082, 0, 0x100ff6, 0, 0x101006, 0, 0x304001f, 0x100ff6, 0, 0x1000002, 0x1000015, 0x5000036, 0x100082, 0, 0x100aa6, 0, 0x7000020, 0x100082, 0,
    0x100ff6, 0, 0x4001, 5, 0x304001f, 0x100ff6, 0, 0x5000036, 0x100082, 0, 0x100aa6, 0, 0x700001e, 0x100082, 0, 0x100ff6, 0, 0x4001, 1, 0x5000036, 0x100042, 0, 0x100ff6, 0, 0x1000007, 0x1000015, 0x5000036, 0x100082, 0, 0x100aa6, 0,
    0x700004f, 0x100082, 0, 0x4001, 0xc, 0x100ff6, 0, 0x304001f, 0x100ff6, 0, 0x1000002, 0x1000015, 0x5000036, 0x100082, 0, 0x100aa6, 0, 0x800004e, 0xd000, 0x100012, 2, 0x100ff6, 0, 0x4001, 4, 0x5000036, 0x100082, 0, 0x100aa6, 0, 0x7000001,
    0x100082, 0, 0x100ff6, 0, 0x4001, 3, 0x7000036, 0x1000f2, 3, 0x4203e46, 0, 0x10003a, 0, 0xa000020, 0x1000f2, 2, 0x100006, 2, 0x4002, 0, 1, 2, 3, 0x7000001, 0x1000f2, 2, 0x100e46, 2, 0x4001, 0x3f800000, 0x7000011, 0x100082, 0, 0x100e46,
    3, 0x100e46, 2, 0x5000036, 0x100042, 1, 0x100556, 0, 0x7000000, 0x100082, 0, 0x100aa6, 1, 0x100ff6, 0, 0x5000036, 0x100022, 0, 0x100ff6, 0, 0x5000036, 0x100082, 0, 0x100aa6, 0, 0x700001e, 0x100082, 0, 0x100ff6, 0, 0x4001, 1, 0x5000036,
    0x100042, 0, 0x100ff6, 0, 0x1000016, 0x800004e, 0xd000, 0x100012, 2, 0x101006, 0, 0x4001, 4, 0x300004c, 0x100006, 2, 0x3000006, 0x4001, 0, 0x5000036, 0x100042, 0, 0x100556, 0, 0x7000000, 0x100042, 0, 0x100aa6, 0, 0x4001, 0x42c80000,
    0x5000036, 0x100022, 0, 0x100aa6, 0, 0x1000002, 0x3000006, 0x4001, 1, 0x3000006, 0x4001, 2, 0x5000036, 0x100042, 0, 0x100556, 0, 0x7000000, 0x100042, 0, 0x100aa6, 0, 0x4001, 0x43c80000, 0x5000036, 0x100022, 0, 0x100aa6, 0, 0x1000002,
    0x100000a, 0x5000036, 0x100042, 0, 0x100556, 0, 0x6000036, 0x100022, 0, 0x80100aa6, 0x41, 0, 0x1000002, 0x1000017, 0x6000036, 0x203012, 1, 0, 0x100006, 0, 0x6000036, 0x203012, 1, 1, 0x4001, 0x40e00000, 0x6000036, 0x203012, 1, 2, 0x4001,
    0x41100000, 0x800004e, 0xd000, 0x100012, 0, 0x101006, 0, 0x4001, 3, 0x7000036, 0x100042, 0, 0x4203006, 1, 0x10000a, 0, 0x7000000, 0x100042, 0, 0x100aa6, 0, 0x4001, 0x3f800000, 0x7000036, 0x4203012, 1, 0x10000a, 0, 0x100aa6, 0,
    0x5000036, 0x100012, 0, 0x100556, 0, 0x800004e, 0xd000, 0x100012, 1, 0x100556, 1, 0x4001, 3, 0x7000036, 0x100022, 0, 0x4203006, 1, 0x10000a, 1, 0x800004e, 0xd000, 0x100012, 1, 0x101006, 0, 0x4001, 5, 0x5000036, 0x100042, 0, 0x100006, 1,
    0x5000036, 0x100082, 0, 0x4001, 0, 0x5000036, 0x1000c2, 0, 0x100e06, 0, 0x700002d, 0x1000f2, 1, 0x100ea6, 0, 0x107e46, 1, 0x8000026, 0xd000, 0x100012, 2, 0x101006, 0, 0x4001, 4, 0x70000a5, 0x100042, 0, 0x100006, 2, 0x107006, 2,
    0x5000036, 0x100012, 2, 0x100006, 0, 0x5000036, 0x100022, 2, 0x100556, 0, 0x5000036, 0x100042, 2, 0x100556, 1, 0x5000036, 0x100082, 2, 0x100aa6, 0, 0x5000036, 0x1020f2, 6, 0x100e46, 2, 0x800004e, 0xd000, 0x100012, 0, 0x101006, 0,
    0x4001, 8, 0x5000083, 0x100022, 0, 0x4001, 0x3c00, 0xa000000, 0x1020f2, 7, 0x6208e46, 0, 4, 0x10000a, 0, 0x100556, 0, 0x100003e,
};

template <size_t N>
Bytes bytes_of(const uint32_t (&words)[N]) {
    const auto* from = reinterpret_cast<const uint8_t*>(words);
    return {from, from + sizeof words};
}
Bytes bytes_of(std::initializer_list<float> numbers) {
    const auto* from = reinterpret_cast<const uint8_t*>(numbers.begin());
    return {from, from + numbers.size() * 4};
}
void add(Bytes& out, uint32_t value) {
    for (int i = 0; i < 4; ++i) out.push_back(uint8_t(value >> i * 8));
}
void add(Bytes& out, float value) { add(out, std::bit_cast<uint32_t>(value)); }
bool near(float a, float b, float most = 1e-3f) { return std::fabs(a - b) <= most; }

constexpr uint32_t kNone = ~0u, kView = uint32_t(-2), kOwn = uint32_t(-3);
// Centimetres, x forward, y right, z up, to the game's: y up.
constexpr Matrix kToGame{0, 0, 0.01f, 0, 0.01f, 0, 0, 0, 0, 0.01f, 0, 0, 0, 0.5f, 0, 1};

struct Draw {
    uint32_t program;
    uint8_t blend, strip, to_camera;
    uint32_t vertices, order, count, first;
    std::array<uint32_t, 4> lists, strides;
    uint32_t values = kNone;  // the first list of numbers for the vertices
};

Bytes effect_file(uint32_t version) {
    Bytes mesh, order, particles, offsets, picture(64);
    for (const auto& [x, y, u, v] : {std::array{0.f, 0.f, 0.f, 0.f}, {100, 0, 1, 0}, {0, 100, 0, 1}, {100, 100, 1, 1}}) {
        for (const float number : {x, y, 0.f, u, v}) add(mesh, number);
        add(mesh, 0xff80ff40u);
    }
    if (version >= 4) add(order, 9u);  // to be stepped over
    for (const uint32_t i : {0u, 1u, 2u, 2u, 1u, 3u}) add(order, i);
    for (const auto& [x, red, alpha] : {std::array{0.f, 4.f, 1.f}, {200, 2, 0.5f}})
        for (const float number : {x, 0.f, 50.f, 20.f, red, 1.f, 0.5f, alpha, 0.f, 0.f, 0.25f, 0.f}) add(particles, number);
    for (const float number : {0.f, 0.f, 10.f, 0.f, 0.f, 0.f, 20.f, 0.f}) add(offsets, number);
    for (size_t i = 0; i < 64; i += 4) picture[i] = 188, picture[i + 1] = 64, picture[i + 2] = 255, picture[i + 3] = 255;
    const std::vector<Bytes> blobs{bytes_of(kSpriteVs), bytes_of(kSpritePs), bytes_of(kMeshVs), bytes_of(kPlainPs), mesh, order, particles, offsets, picture, bytes_of({0.25f, 1, 0.5f, 0}), {1, 2, 3, 4}};

    Bytes out{'S', 'Z', 'F', 'X'};
    const std::vector<Draw> draws{{0, 1, 1, 0, 4, kNone, 0, 0, {kNone, kNone, kNone, kNone}, {}, kOwn},
        {1, 0, 0, 0, 0, 5, 6, 1, {4, kNone, kView, kView}, {24, 16, 0, 0}},
        {2, 0, 0, 0, 0, 5, 6, 1, {4, kNone, kView, kView}, {24, 16, 0, 0}},
        {1, 3, 0, 1, 0, 5, 6, 1, {4, kNone, kView, kView}, {24, 16, 0, 0}},
        {3, 0, 1, 0, 4, kNone, 0, 0, {kNone, kNone, kNone, kNone}, {}}};
    for (const uint32_t number : {version, 0u, 4u, uint32_t(blobs.size()), 4u, 1u, uint32_t(draws.size())}) add(out, number);
    for (const float number : kToGame) add(out, number);
    for (const float number : {1.f, 0.f, 0.f, 0.f}) add(out, number);
    uint32_t at = 0;
    for (const Bytes& blob : blobs) add(out, at), add(out, uint32_t(blob.size())), at += uint32_t(blob.size());
    for (const auto& [vertices, pixels] : {std::pair{0u, 1u}, {2, 3}, {2, 10}, {10, 3}}) {
        add(out, vertices), add(out, pixels), add(out, vertices == 2 ? 4u : 0u);
        if (vertices != 2) continue;
        for (const auto& input : {std::array{0u, 6u, 0u, 0u, 0u}, {1, 16, 0, 12, 0}, {2, 28, 0, 20, 0}, {3, 2, 1, 0, 1}})
            for (const uint32_t number : input) add(out, number);
    }
    for (const uint32_t number : {4u, 4u, 29u, 1u, 8u}) add(out, number);
    for (const Draw& draw : draws) {
        const uint32_t lists = version >= 4 ? 4 : 3, slots = version >= 4 ? 16 : 8;
        add(out, draw.program), out.insert(out.end(), {draw.blend, draw.strip, draw.to_camera, 0});
        add(out, draw.vertices), add(out, draw.order), add(out, draw.count);
        if (version >= 4) add(out, draw.first);
        for (uint32_t i = 0; i < lists; ++i) add(out, draw.lists[i]);
        for (uint32_t i = 0; i < lists; ++i) add(out, draw.strides[i]);
        for (uint32_t i = 0; i < 12; ++i) add(out, i % 6 == 0 ? kView : i == 7 ? 9u : kNone);
        for (uint32_t i = 0; i < slots * 2; ++i) add(out, i == slots ? 0u : kNone);
        add(out, 2u);  // the second picture of the pixels is the depth of the scene
        for (uint32_t i = 0; i < 4; ++i) add(out, 0u);
        for (uint32_t i = 0; version >= 3 && i < 32; ++i)
            for (const uint32_t number : {i ? kNone : draw.values, 0u, i ? 0u : 96u, i ? 0u : 48u, 0u}) add(out, number);
    }
    const std::vector<std::vector<std::array<uint32_t, 3>>> frames{{{0, 2, 6}, {99, 1, 0}, {0, 1, 99}}, {}, {{1, 2, 7}, {2, 1, 7}, {3, 1, 7}, {4, 1, 7}}, {{0, 1, 6}}};
    for (const auto& frame : frames) {
        add(out, uint32_t(frame.size()));
        if (version >= 2) add(out, uint32_t(&frame == &frames[3])), add(out, 0.f), add(out, 0.f), add(out, 0.f);
        for (const auto& draw : frame)
            for (const uint32_t number : draw) add(out, number);
    }
    out.resize((out.size() + 15) / 16 * 16);
    for (const Bytes& blob : blobs) out.insert(out.end(), blob.begin(), blob.end());
    return out;
}

float shown(float light) { return std::pow(std::clamp(light * (2.51f * light + 0.03f) / (light * (2.43f * light + 0.59f) + 0.14f), 0.f, 1.f), 1 / 2.2f); }

// The game's camera 10 in front of the effect, looking back at it; the effect is at 1 2 3, turned a quarter, and leans, which must not matter.
const SzView kFrom{{0, 0, -2, 0, 0, 2, 1, 0, 2, 0, 0, 0, 1, 2, 3, 1}, {-1, 0, 0, 0, 0, 1, 0, 0, 0, 0, -1, 0, 1, -2, 13, 1}};

void check_programs() {
    const Bytes file = bytes_of(kAllVs);
    const ShaderCode code(file);
    assert(!code.for_pixels && code.inputs.size() == 1 && code.outputs.size() == 8);
    ShaderData data;
    std::vector<float> view(1200), numbers(20);
    std::vector<uint32_t> raw(40);
    for (size_t i = 0; i < view.size(); ++i) view[i] = float(i);
    for (size_t i = 0; i < numbers.size(); ++i) numbers[i] = float(i) * 3;
    for (size_t i = 0; i < raw.size(); ++i) raw[i] = std::bit_cast<uint32_t>(float(i) / 7);
    data.numbers[0] = {reinterpret_cast<const uint8_t*>(view.data()), view.size() * 4};
    data.lists[1] = {{reinterpret_cast<const uint8_t*>(numbers.data()), numbers.size() * 4}, 0, 2};
    data.lists[2] = {{reinterpret_cast<const uint8_t*>(raw.data()), 20 * 4}, 0, 0};
    ShaderWork work;
    code.prepare(work);
    for (uint32_t i = 0; i < kLanes; ++i) work.in(0, 0).at[i] = i;
    work.steps = 10000;
    code.run(data, work);
    for (uint32_t v = 0; v < kLanes; ++v) {
        const float x = float(v) * 0.37f - 3;
        const auto is = [&](uint32_t place, std::array<float, 4> right) {
            for (uint32_t part = 0; part < 4; ++part) assert(near(work.out(place, part).number(v), right[part], 1e-4f * std::max(1.f, std::fabs(right[part]))));
        };
        const auto is_whole = [&](uint32_t place, std::array<uint32_t, 4> right) {
            for (uint32_t part = 0; part < 4; ++part) assert(work.out(place, part).at[v] == right[part]);
        };
        is(0, {std::sin(x), std::cos(x), std::exp2(x), std::log2(std::fabs(x) + 1)});
        is(1, {std::sqrt(std::fabs(x)), 1 / std::sqrt(std::fabs(x) + 1), x - std::floor(x), std::clamp(x, 0.f, 1.f)});
        is(2, {std::floor(x), std::ceil(x), std::nearbyint(x), std::trunc(x)});
        is(3, {std::min(x, 1.f), std::max(x, -1.f), x > 0 ? x * 2 : -x, x * x + x + 6});
        const int less = int(v) - 9;
        is_whole(4, {(v << 3) ^ 5, v * 7 % 5, uint32_t(less) >> 2, uint32_t(less >> 1)});
        assert(half_float(uint16_t(work.out(5, 1).at[v])) == 0 || near(half_float(uint16_t(work.out(5, 1).at[v])), x, 0.01f));
        is_whole(5, {uint32_t(std::popcount(v)), work.out(5, 1).at[v], uint32_t(std::bit_width(v + 1) - 1), uint32_t(int(x))});
        float sum = 0, own[3] = {x, 7, 9};
        for (uint32_t i = 0; i < std::min(v, 13u); ++i)
            if (i != 5) sum += float((i & 3) * 4 + i % 4 + 1);
        sum = v % 4 == 0 ? sum + 100 : v % 4 == 3 ? -sum : sum + 400;
        own[v % 3] += 1;
        is(6, {sum, own[(v + 1) % 3], float(v % 5 * 4 + 1) * 3, v < 20 ? float(v) / 7 : 0});
        for (uint32_t part = 0; part < 4; ++part) assert(work.out(7, part).number(v) == float((v % 8 + 4) * 4 + part) + 1);
    }
    work.steps = 50;
    try {
        code.run(data, work);
        assert(false);
    } catch (const std::runtime_error&) {
    }
}

void check_effect() {
    SzEffect effect(effect_file(4));
    assert(effect.frames() == 4 && effect.refused().size() == 2);
    assert(effect.draw(-1, kFrom).empty() && effect.draw(4, kFrom).empty() && effect.draw(NAN, kFrom).empty() && effect.draw(1, kFrom).empty());

    // Two particles that face the camera, which looks along -z with x to its left.
    auto draws = effect.draw(0.9f, kFrom);
    assert(draws.size() == 1 && draws[0].blend == 1 && draws[0].corners.size() == 12 && draws[0].tests_depth && !draws[0].writes_depth);
    for (size_t i = 0; i < 12; ++i) {
        const EffectCorner& corner = draws[0].corners[i];
        const size_t number = std::array{0, 1, 2, 1, 2, 3}[i % 6];
        const float x = float(number & 1) - 0.5f, y = float(number >> 1) - 0.5f, along = i < 6 ? 0 : 2;
        // The first is 50 above the middle; the second 200 further in front of the effect, which is the game's x now.
        assert(near(corner.at[1], 2 + 0.5f + 0.5f + y * 0.2f) && near(corner.at[0], 1 + along - x * 0.2f) && near(corner.at[2], 3));
        assert(near(corner.uv[0], (0.5f + 63 * (x + 0.5f)) / 64) && near(corner.uv[1], (0.5f + 63 * (y + 0.5f)) / 64) && corner.colour[3] == 1);
        const PlainPicture& picture = effect.picture(draws[0].picture);
        assert(picture.width == 64 && picture.pixels.size() == 64 * 64 * 4);
        const float light = std::pow((188.f / 255 + 0.055f) / 1.055f, 2.4f) * 4 * 0.25f;
        assert(near(float(picture.pixels[0]) / 255, shown(light), 0.01f) && near(corner.colour[0], i < 6 ? 1 : std::pow(0.25f, 1 / 2.2f), 0.01f));
    }
    // Another time only means another picture if something changed.
    const uint32_t version = effect.version(draws[0].picture);
    effect.draw(0.2f, kFrom);
    assert(effect.version(draws[0].picture) == version);

    // The solid one that is fixed to the camera comes first, then two copies of a mesh, then the one without a program for its pixels.
    draws = effect.draw(2, kFrom);
    assert(draws.size() == 3 && draws[0].corners.size() == 6 && draws[1].corners.size() == 12 && draws[2].corners.size() == 6 && draws[1].blend == 0);
    const auto at = [&](size_t draw, size_t corner, Vec right) {
        for (size_t i = 0; i < 3; ++i) assert(near(draws[draw].corners[corner].at[i], right[i]));
    };
    at(0, 0, {1, 2.1f, 13}), at(0, 1, {1, 2.1f, 12}), at(0, 2, {0, 2.1f, 13});
    at(1, 0, {1, 2.6f, 3}), at(1, 1, {2, 2.6f, 3}), at(1, 2, {1, 2.6f, 2}), at(1, 6, {1, 2.7f, 3});
    const PlainPicture& mesh = effect.picture(draws[1].picture);
    const auto pixel = [&](size_t x, size_t y) { return std::span(mesh.pixels).subspan((y * 64 + x) * 4, 4); };
    assert(pixel(0, 0)[3] == 0 && pixel(0, 63)[3] == 255 && pixel(0, 63)[0] == 0 && near(pixel(63, 63)[1], 255 * shown(1), 2));
    const float part = 32.f / 63;  // red is 64 of 255 in the corners
    assert(near(float(pixel(32, 63)[0]) / 255 * draws[1].corners[0].colour[0], shown(part * 64 / 255), 0.02f));
    const PlainPicture& plain = effect.picture(draws[2].picture);
    assert(plain.width == 32 && plain.pixels[0] == 188 && plain.pixels[1] == 64 && near(draws[2].corners[0].colour[1], 1));

    // The last frame hides what is behind it, and with these numbers the screen gets darker.
    SzEffect other(effect_file(4), "# numbers\nerase_g = 0.5\r\nerase_margin=2\ndim=0.5\ndim_start=1\ndim_end=9\ndim_ramp=1\nexposure=x\n");
    draws = other.draw(3, kFrom);
    assert(draws.size() == 3 && draws[0].picture == -1 && draws[0].tests_depth && draws[0].corners[0].colour == (std::array{0.f, 0.5f, 0.f, 1.f}) && near(draws[0].corners[0].at[2], 3 - 2));
    assert(!draws[1].tests_depth && draws[1].corners[0].colour == (std::array{0.01f, 0.03f, 0.12f, 0.5f}) && draws[2].blend == 1);

    for (const uint32_t older : {1u, 2u, 3u}) {
        SzEffect old(effect_file(older));
        draws = old.draw(2, kFrom);
        assert(draws.size() == 3);
        at(1, 1, {2, 2.6f, 3}), at(1, 6, {1, 2.7f, 3});
    }
}

void check_broken() {
    const Bytes file = effect_file(4);
    const auto play = [](Bytes bytes) {
        try {
            SzEffect effect(std::move(bytes));
            for (const float frame : {0.f, 2.f, 3.f})
                for (const SzDraw& draw : effect.draw(frame, kFrom)) {
                    if (draw.picture >= 0) assert(effect.picture(draw.picture).pixels.size() == size_t(effect.picture(draw.picture).width) * effect.picture(draw.picture).height * 4);
                    for (const EffectCorner& corner : draw.corners)
                        for (const float number : {corner.at[0], corner.at[1], corner.at[2], corner.colour[0], corner.colour[3], corner.uv[0], corner.uv[1]}) assert(std::isfinite(number));
                }
        } catch (const std::runtime_error&) {
            return false;
        }
        return true;
    };
    assert(play(file));
    for (size_t size = 0; size < file.size(); size += size < 200 ? 1 : 37) assert(!play(Bytes(file.begin(), file.begin() + ptrdiff_t(size))));
    std::mt19937 random(1);
    int played = 0;
    for (int i = 0; i < 4000; ++i) {
        Bytes bytes = file;
        for (uint32_t left = random() % 6 + 1; left; --left) {
            const size_t at = random() % bytes.size() / 4 * 4;
            const uint32_t value = std::array{0u, 1u, 0x7fc00000u, 0x7fffffffu, 0xffffffffu, uint32_t(random()), uint32_t(random() % 64)}[random() % 7];
            if (random() % 2) std::memcpy(&bytes[at], &value, 4);
            else bytes[at + random() % 4] ^= uint8_t(1 << random() % 8);
        }
        played += play(std::move(bytes));
    }
    assert(played > 100);
}

}  // namespace

int main() {
    check_programs();
    check_effect();
    check_broken();
    std::puts("sz effects: ok");
}
