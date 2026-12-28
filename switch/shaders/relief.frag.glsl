#version 460
//@PPU@
// Voxel view, at one texel per GBA pixel: inside a figure, how far its edge is
// (1 to 4, bits 0-2); and how far the nearest figure is (0 to 8, from bit 4).
layout(location = 0) out uint texel;
#ifdef RELIEF_ROWS
layout(binding = 0) uniform usampler2D spriteLayer;
void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    int S = int(f.opt.x), last = int(f.wide.y) - 1, edge = 4, near_ = 8;
    for (int d = -7; d <= 7; ++d) {
        bool in_ = (texelFetch(spriteLayer, ivec2(clamp(p.x + d, 0, last), p.y) * S + S / 2, 0).r & 0x80000u) != 0u;
        if (in_) near_ = min(near_, abs(d));
        else edge = min(edge, abs(d));
    }
    texel = uint(edge) | uint(near_) << 4u;
}
#else
layout(binding = 0) uniform usampler2D rows;
void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    int near_ = 8;
    float edge = 16.0;
    for (int d = -7; d <= 7; ++d) {
        uint t = texelFetch(rows, ivec2(p.x, clamp(p.y + d, 0, 159)), 0).r;
        near_ = min(near_, max(abs(d), int(t >> 4u)));
        float e = float(t & 7u);
        edge = min(edge, e * e + float(d * d));
    }
    texel = uint(min(sqrt(edge) + 0.5, 4.0)) | uint(near_) << 4u;
}
#endif
