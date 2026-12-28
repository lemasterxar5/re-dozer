// Shared by every PPU stage; the build pastes it after each file's #version.
struct Line {
    uvec4 ctl;    // DISPCNT + window rows, BLDCNT|BLDALPHA, BLDY|priorities << 8|MOSAIC, WININ|WINOUT
    uvec4 sel;    // WIN0H|WIN1H, palette version|backdrop colour, VRAM version, layer order | count | open sides
    uvec4 cnt;    // BGxCNT
    uvec4 ofs;    // BGxHOFS | BGxVOFS
    ivec4 ref;    // affine reference points of this line
    ivec4 step_;  // their change towards the next line
    ivec4 dx;     // BG2PA BG2PC BG3PA BG3PC
    uvec4 shift;  // movement still to come of each background, s16 x | y, internal pixels
};
layout(std140, binding = 0) uniform Frame {
    uvec4 base;   // word offsets: palettes, page maps, sprites, VRAM
    uvec4 opt;    // scale, smooth, sprite window present, extra pixels per side
    uvec4 wide;   // word offset of the level maps, picture width, backgrounds with one
    uvec4 origin; // background coordinates of their first tile, x | y << 16
    Line lines[160];
    vec4 eye;     // voxel view: slope of the middle ray (xy), change per pixel from it (z), thickness of the level (w)
    uvec4 role;   // what each background is there: 0 absent, 1 flat in front, 2 blocks, 3 wall, 4 and 5 beyond
    uvec4 vox;    // word offset of the solid tiles, background with the blocks, its priority, 1: things in empty cells stand off the wall
    uvec4 back;   // backgrounds at the wall, beyond and farthest, 4: none; bits: 2 figures behind the blocks, 4 flat layers, 8 blending
                  // that needs the general shader everywhere, 16 a turned flat layer
    vec4 unit;    // GBA pixels per internal pixel, extra pixels per side, scale, picture width in internal pixels
} f;
const vec2 Light = vec2(-0.55, -0.75);   // towards the light, per pixel towards the viewer
layout(std430, binding = 0) readonly buffer Memory { uint mem[]; };

// Byte of video memory as line `ver` saw it. Version 0 is the memory in place;
// later ones share every page that did not change.
uint vram8(uint ver, uint a) {
    uint page = a >> 11u;
    if (ver != 0u) {
        uint pair = mem[f.base.y + ver * 24u + (page >> 1u)];
        page = (page & 1u) != 0u ? pair >> 16u : pair & 0xFFFFu;
    }
    uint w = mem[f.base.w + page * 512u + ((a & 2047u) >> 2u)];
    return (w >> ((a & 3u) * 8u)) & 0xFFu;
}
uint palette(uint ver, uint i) {
    uint w = mem[f.base.x + (ver & 0xFFFFu) * 256u + (i >> 1u)];
    return ((i & 1u) != 0u ? w >> 16u : w) & 0x7FFFu;
}
int s16(uint v) { return int(v << 16u) >> 16; }
// Exact floor(n / d) for |n| < 2^24 and 0 < d < 256. The GPU has no integer
// divider and its float stand-in is off by one at times, so correct it.
int floorDiv(int n, int d) {
    int q = int(floor(float(n) / float(d))), r = n - q * d;
    return r < 0 ? q - 1 : r >= d ? q + 1 : q;
}
ivec2 floorDiv(ivec2 n, int d) { return ivec2(floorDiv(n.x, d), floorDiv(n.y, d)); }
// 8.8 matrix products at S internal pixels per GBA pixel -> texel.
int texelOf(int n, int S) { return floorDiv(n >> 8, S); }
// Mosaic: snap to the top-left of an m-sized block.
int snap(int v, int m) { return floorDiv(v, m) * m; }
const uint None = 0xFFFFu;

// A text layer at screen position px; it may lie outside the 240x160 the game
// draws. Level layers go on there from the level's own map, others only where
// their map has something to show, or `everywhere`.
uint textLayer(Line l, uint bg, ivec2 px, bool everywhere) {
    uint cnt = l.cnt[bg], ofs = l.ofs[bg];
    if ((cnt & 0x40u) != 0u) {
        ivec2 m = ivec2((l.ctl.z >> 16u) & 15u, (l.ctl.z >> 20u) & 15u) + 1;
        px = ivec2(snap(px.x, m.x), snap(px.y, m.y));
    }
    bool level = (f.wide.z & (1u << bg)) != 0u;
    if (!level && !everywhere && ((px.x < 0 && (l.sel.w >> (24u + bg * 2u) & 1u) == 0u) || (px.x >= 240 && (l.sel.w >> (24u + bg * 2u) & 2u) == 0u))) return None;
    uint sizeX = (cnt >> 14u) & 1u, sizeY = cnt >> 15u;
    uint x = (uint(px.x) + (ofs & 0xFFFFu)) & (256u * (sizeX + 1u) - 1u);
    uint y = (uint(px.y) + (ofs >> 16u)) & (256u * (sizeY + 1u) - 1u);
    uint block = (y >> 8u) * (sizeX + 1u) + (x >> 8u);
    uint at = ((cnt >> 8u) & 31u) * 0x800u + block * 0x800u + ((y >> 3u) & 31u) * 64u + ((x >> 3u) & 31u) * 2u;
    uvec2 p = uvec2(x, y) & 7u;
    uint entry;
    if (level && (px.x < 0 || px.x >= 240 || px.y < 0 || px.y >= 160)) {
        // Not f.origin[bg]: uam's code read the wrong word for a component of a
        // uniform vector chosen by a variable.
        uint o = bg == 0u ? f.origin.x : bg == 1u ? f.origin.y : bg == 2u ? f.origin.z : f.origin.w, u = (uint(px.x) + (ofs & 0xFFFFu) - (o & 0xFFFFu)) & 511u, v = (uint(px.y) + (ofs >> 16u) - (o >> 16u)) & 511u;
        if (u >= 384u || v >= 256u) return None;
        uint i = (v >> 3u) * 48u + (u >> 3u), w = mem[f.wide.x + bg * 768u + (i >> 1u)];
        entry = (i & 1u) != 0u ? w >> 16u : w & 0xFFFFu;
    } else {
        entry = vram8(l.sel.z, at) | vram8(l.sel.z, at + 1u) << 8u;
    }
    if ((entry & 0x400u) != 0u) p.x = 7u - p.x;
    if ((entry & 0x800u) != 0u) p.y = 7u - p.y;
    uint chars = ((cnt >> 2u) & 3u) * 0x4000u, tile = entry & 0x3FFu, c;
    if ((cnt & 0x80u) != 0u) {
        uint a = chars + tile * 64u + p.y * 8u + p.x;
        c = a < 0x10000u ? vram8(l.sel.z, a) : 0u;
    } else {
        uint a = chars + tile * 32u + p.y * 4u + (p.x >> 1u);
        c = a < 0x10000u ? (vram8(l.sel.z, a) >> ((p.x & 1u) * 4u)) & 15u : 0u;
        if (c != 0u) c += (entry >> 12u) * 16u;
    }
    return c == 0u ? None : palette(l.sel.y, c);
}

// Rotated / scaled layer, evaluated at the internal resolution.
uint affineLayer(Line l, uint bg, ivec2 at, ivec2 px) {
    int S = int(f.opt.x);
    uint cnt = l.cnt[bg];
    ivec2 sub = f.opt.y != 0u ? ivec2(at.x, at.y - px.y * S) : ivec2(px.x * S, 0);
    if ((cnt & 0x40u) != 0u) {
        int m = int((l.ctl.z >> 16u) & 15u) + 1;
        sub = ivec2(snap(px.x, m) * S, 0);
    }
    ivec2 ref = bg == 2u ? l.ref.xy : l.ref.zw, stepY = bg == 2u ? l.step_.xy : l.step_.zw;
    ivec2 dx = bg == 2u ? l.dx.xy : l.dx.zw;
    ivec2 t = ivec2(texelOf(ref.x * S + dx.x * sub.x + stepY.x * sub.y, S),
                    texelOf(ref.y * S + dx.y * sub.x + stepY.y * sub.y, S));
    int size = 128 << (cnt >> 14u);
    if ((cnt & 0x2000u) != 0u) t &= size - 1;
    else if (any(lessThan(t, ivec2(0))) || any(greaterThanEqual(t, ivec2(size)))) return None;
    uvec2 u = uvec2(t);
    uint tile = vram8(l.sel.z, ((cnt >> 8u) & 31u) * 0x800u + (u.y >> 3u) * (uint(size) >> 3u) + (u.x >> 3u));
    uint a = ((cnt >> 2u) & 3u) * 0x4000u + tile * 64u + (u.y & 7u) * 8u + (u.x & 7u);
    uint c = a < 0x10000u ? vram8(l.sel.z, a) : 0u;
    return c == 0u ? None : palette(l.sel.y, c);
}
