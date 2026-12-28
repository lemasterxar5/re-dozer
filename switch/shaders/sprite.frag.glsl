#version 460
//@PPU@
// Sprite texels. Drawn sprites write colour | priority << 16 | blended << 18 |
// opaque << 19; with SPRITE_WINDOW the pass writes the window mask instead.
layout(location = 0) flat in uvec4 attr;
layout(location = 1) flat in ivec4 box;
#ifdef SPRITE_FINAL
// Fixed to the screen in the voxel view: straight onto the finished picture.
// Blending is colour + alpha * what is there.
layout(binding = 1) uniform usampler2D spriteWindow;
layout(location = 0) out vec4 texel;
bool between(uint range, uint x) {
    uint a = range >> 8u, b = range & 0xFFu;
    return a <= b ? (x >= a && x < b) : (x >= a || x < b);
}
#else
layout(location = 0) out uint texel;
#endif
void main() {
    int S = int(f.opt.x);
    ivec2 at = ivec2(gl_FragCoord.xy) - ivec2(int(f.opt.w) * S, 0), px = floorDiv(at, S);
    uvec4 ctl = f.lines[px.y].ctl, sel = f.lines[px.y].sel;
    uint dispcnt = ctl.x;
    if ((dispcnt & 0x1080u) != 0x1000u) discard;
#ifdef SPRITE_WINDOW
    if ((dispcnt & 0x8000u) == 0u) discard;
#endif
    ivec2 size = ivec2(box.z & 0xFF, box.z >> 8), area = ivec2(box.w & 0xFF, box.w >> 8);
    if ((attr.x & 0x1000u) != 0u) {
        ivec2 m = ivec2((ctl.z >> 24u) & 15u, ctl.z >> 28u) + 1;
        at = max(ivec2(snap(px.x, m.x), snap(px.y, m.y)) * S, box.xy);
    }
    at -= box.xy;   // from the corner of the sprite
    ivec2 t;
    if ((attr.x & 0x100u) != 0u) {
        if (f.opt.y == 0u) at = floorDiv(at, S) * S;
        ivec2 d = at - area / 2 * S;
        t.x = texelOf(s16(attr.z) * d.x + (int(attr.z) >> 16) * d.y, S) + size.x / 2;
        t.y = texelOf(s16(attr.w) * d.x + (int(attr.w) >> 16) * d.y, S) + size.y / 2;
        if (any(lessThan(t, ivec2(0))) || any(greaterThanEqual(t, size))) discard;
    } else {
        t = floorDiv(at, S);
        if ((attr.x & 0x10000000u) != 0u) t.x = size.x - 1 - t.x;
        if ((attr.x & 0x20000000u) != 0u) t.y = size.y - 1 - t.y;
    }
    uvec2 cell = uvec2(t) >> 3u, in_ = uvec2(t) & 7u;
    bool wide = (attr.x & 0x2000u) != 0u;   // 8 bits per pixel
    uint unit = wide ? 2u : 1u;
    // Tiles are numbered in units of 32 bytes for both depths; only the 2D layout
    // ignores the lowest bit at 8 bits per pixel. Past the end they start again;
    // in the 2D sheet, 32 by 32, each row and each column on its own.
    uint flat1 = (attr.y & 0x3FFu) + cell.y * (uint(size.x) >> 3u) * unit + cell.x * unit;
    uint base = attr.y & (wide ? 0x3FEu : 0x3FFu);
    uint sheet = ((base + cell.y * 32u) & 0x3E0u) | ((base + cell.x * unit) & 0x1Fu);
    uint tile = (dispcnt & 0x40u) != 0u ? flat1 & 0x3FFu : sheet;
    if ((dispcnt & 7u) >= 3u && tile < 512u) discard;
    uint a = 0x10000u + ((tile * 32u + (wide ? in_.y * 8u + in_.x : in_.y * 4u + (in_.x >> 1u))) & 0x7FFFu);
    uint c = vram8(sel.z, a);
    if (!wide) {
        c = (c >> ((in_.x & 1u) * 4u)) & 15u;
        if (c != 0u) c += ((attr.y >> 12u) & 15u) * 16u;
    }
    if (c == 0u) discard;
#ifdef SPRITE_WINDOW
    texel = 1u;
#elif defined(SPRITE_FINAL)
    uint control = 0x3Fu, x = uint(clamp(px.x, 0, 239));
    if ((dispcnt & 0xE000u) != 0u) {
        if ((dispcnt & 0x10000u) != 0u && between(sel.x & 0xFFFFu, x)) control = ctl.w & 0x3Fu;
        else if ((dispcnt & 0x20000u) != 0u && between(sel.x >> 16u, x)) control = (ctl.w >> 8u) & 0x3Fu;
        else if ((dispcnt & 0x8000u) != 0u && f.opt.z != 0u && texelFetch(spriteWindow, ivec2(gl_FragCoord.xy), 0).r != 0u) control = (ctl.w >> 24u) & 0x3Fu;
        else control = (ctl.w >> 16u) & 0x3Fu;
    }
    if ((control & 0x10u) == 0u) discard;
    c = palette(sel.y, 256u + c);
    vec3 own = vec3(c & 31u, c >> 5u & 31u, c >> 10u & 31u) / 31.0;
    float rest = 0.0, k = float(min(ctl.z & 31u, 16u)) / 16.0;
    uint effect = ctl.y >> 6u & 3u;
    if (((attr.x >> 10u) & 3u) == 1u && (ctl.y & 0x3F00u) != 0u) {
        own *= float(min(ctl.y >> 16u & 31u, 16u)) / 16.0;
        rest = float(min(ctl.y >> 24u & 31u, 16u)) / 16.0;
    } else if ((control & 0x20u) != 0u && (ctl.y & 16u) != 0u && effect >= 2u) own = effect == 2u ? own + (vec3(1.0) - own) * k : own * (1.0 - k);
    texel = vec4(own, rest);
#else
    texel = palette(sel.y, 256u + c) | ((attr.y >> 10u) & 3u) << 16u | (((attr.x >> 10u) & 3u) == 1u ? 1u << 18u : 0u) | 1u << 19u;
#endif
}
