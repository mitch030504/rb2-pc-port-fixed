#version 450
// The last step of a picture on its way to a larger window: AMD's FSR 1 (EASU) in one pass, in place of the plain filter.
#extension GL_GOOGLE_include_directive : enable
#define A_GPU 1
#define A_GLSL 1
#include "ffx_a.h"
layout(set = 0, binding = 0) uniform texture2D source;
layout(set = 0, binding = 1) uniform sampler source_sampler;
layout(push_constant) uniform Constants { layout(offset = 16) ivec2 offset; vec2 size_inv; } constants;
layout(location = 0) out vec4 color;
#define FSR_EASU_F 1
AF4 FsrEasuRF(AF2 p) { return textureGather(sampler2D(source, source_sampler), p, 0); }
AF4 FsrEasuGF(AF2 p) { return textureGather(sampler2D(source, source_sampler), p, 1); }
AF4 FsrEasuBF(AF2 p) { return textureGather(sampler2D(source, source_sampler), p, 2); }
#include "ffx_fsr1.h"
void main() {
    const vec2 from = vec2(textureSize(sampler2D(source, source_sampler), 0)), to = 1.0 / constants.size_inv;
    AU4 a, b, c, d;
    FsrEasuCon(a, b, c, d, from.x, from.y, from.x, from.y, to.x, to.y);
    vec3 pixel;
    FsrEasuF(pixel, AU2(ivec2(gl_FragCoord.xy) - constants.offset), a, b, c, d);
    color = vec4(pixel, 1.0);
}
