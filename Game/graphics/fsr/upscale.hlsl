// The last step of a picture on its way to a larger window: AMD's FSR 1 (EASU) in one pass, in place of the plain filter.
#define A_GPU 1
#define A_HLSL 1
#include "ffx_a.h"
Texture2D<float4> source : register(t0);
SamplerState source_sampler : register(s0);
cbuffer Constants : register(b0) { int2 offset; float2 size_inv; };
#define FSR_EASU_F 1
AF4 FsrEasuRF(AF2 p) { return source.GatherRed(source_sampler, p); }
AF4 FsrEasuGF(AF2 p) { return source.GatherGreen(source_sampler, p); }
AF4 FsrEasuBF(AF2 p) { return source.GatherBlue(source_sampler, p); }
#include "ffx_fsr1.h"
float4 main(float4 at : SV_Position) : SV_Target {
    float2 from; source.GetDimensions(from.x, from.y);
    const float2 to = 1.0 / size_inv;
    AU4 a, b, c, d;
    FsrEasuCon(a, b, c, d, from.x, from.y, from.x, from.y, to.x, to.y);
    AF3 pixel;
    FsrEasuF(pixel, AU2(int2(at.xy) - offset), a, b, c, d);
    return float4(pixel, 1.0);
}
