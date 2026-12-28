#version 460
//@PPU@
// Voxel view: how far a ray can go from each texel of the block layer without
// meeting a block, so that it crosses empty space in one or two steps.
#ifdef REACH_ROWS
layout(binding = 0) uniform usampler2D grain;
layout(location = 0) out uint texel;
void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    int best = 16;
    for (int d = -15; d <= 15; ++d) {
        uint t = texelFetch(grain, ivec2(clamp(p.x + d, 0, 335), p.y), 0).r;
        if ((t & 0x20000u) != 0u || (t & 0x18000u) == 0x18000u) best = min(best, abs(d));
    }
    texel = uint(best);
}
#else
layout(binding = 0) uniform usampler2D grain;
layout(binding = 1) uniform usampler2D rows;
layout(location = 0) out uint texel;   // the texel, free radius << 18, 1 << 22: the light does not reach the wall here, 1 << 23: nor what stands off it
void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    int best = 16;
    for (int d = -15; d <= 15; ++d) best = min(best, max(abs(d), int(texelFetch(rows, ivec2(p.x, clamp(p.y + d, 0, 223)), 0).r)));
    float depth = f.eye.w, stand = depth * 0.45;
    uint dark = 0u;
    for (int k = 1; k <= 5; ++k) {
        float up = (depth - 0.5) * float(k) / 5.0;
        uint t = texelFetch(grain, clamp(ivec2(floor(vec2(p) + 0.5 + Light * up)), ivec2(0), ivec2(335, 223)), 0).r;
        if ((t & 0x18000u) == 0x18000u || ((t & 0x20000u) != 0u && depth - up > stand + 0.5)) dark = 1u;
    }
    for (int k = 1; k <= 3; ++k) {
        uint t = texelFetch(grain, clamp(ivec2(floor(vec2(p) + 0.5 + Light * (stand - 0.5) * float(k) / 3.0)), ivec2(0), ivec2(335, 223)), 0).r;
        if ((t & 0x18000u) == 0x18000u) dark |= 2u;
    }
    texel = texelFetch(grain, p, 0).r | uint(max(best - 1, 0)) << 18u | dark << 22u;
}
#endif
