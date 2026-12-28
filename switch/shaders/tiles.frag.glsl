#version 460
//@PPU@
// Voxel view, one texel per 8 x 8 GBA pixels: the simplest shader that will do
// there. 0 anything, 1 only fronts of blocks, 2 only the wall, 3 flat layers too.
layout(binding = 0) uniform usampler2D starts;
layout(binding = 1) uniform usampler2D relief;
layout(location = 0) out uint kind;
void main() {
    ivec2 tile = ivec2(gl_FragCoord.xy) * 8, last = ivec2(int(f.wide.y) - 1, 159);
    uint flags = f.back.w, every = 0x7Fu, some = 0u;
    bool plain = (flags & 8u) == 0u;
    for (int k = 0; k < 64; ++k) {
        ivec2 at = min(tile + ivec2(k & 7, k >> 3), last);
        uint s = texelFetch(starts, at, 0).r;
        every &= s;
        some |= s ^ 127u;
    }
    // Figures and their sides; the middle of each quarter answers for all of it.
    bool open = true;   // no figure next to the wall either
    for (int k = 0; k < 4; ++k) {
        ivec2 at = tile + ivec2(2 + (k & 1) * 4, 2 + (k >> 1) * 4);
        plain = plain && texelFetch(relief, min(at, last), 0).r >> 4u == 8u;
        if ((flags & 2u) != 0u) {
            vec2 p = vec2(at) - vec2(float(f.opt.w), 0.0), slope = f.eye.xy + (p - vec2(120.0, 80.0)) * f.eye.z;
            ivec2 q = at + ivec2(floor(slope * (f.eye.w - 5.0) + 0.5));
            open = open && texelFetch(relief, clamp(q, ivec2(0), last), 0).r >> 4u == 8u;
        }
    }
    for (int k = 0; k < 8; ++k) plain = plain && (f.lines[min(tile.y + k, 159)].ctl.x & 0xE080u) == 0u;
    // start.frag: 126 where every ray meets the front of a block at once, 127 where none meets anything.
    kind = (some & 128u) != 0u ? 3u : !plain ? 0u : some == 1u && every == 126u ? 1u : some == 0u && open ? 2u : 0u;
}
