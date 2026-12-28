#version 460
//@PPU@
// Backgrounds, windows and colour effects, over the sprite layer drawn before.
layout(binding = 0) uniform usampler2D spriteLayer;
layout(binding = 1) uniform usampler2D spriteWindow;
layout(location = 0) out vec4 colour;

uint bitmapLayer(Line l, uint mode, ivec2 px) {
    if (px.x < 0 || px.x >= 240) return None;
    uint page = (l.ctl.x & 0x10u) != 0u ? 0xA000u : 0u, a;
    if (mode == 4u) {
        uint c = vram8(l.sel.z, page + uint(px.y * 240 + px.x));
        return c == 0u ? None : palette(l.sel.y, c);
    }
    if (mode == 3u) a = uint(px.y * 240 + px.x) * 2u;
    else if (px.x < 160 && px.y < 128) a = page + uint(px.y * 160 + px.x) * 2u;
    else return None;
    return (vram8(l.sel.z, a) | vram8(l.sel.z, a + 1u) << 8u) & 0x7FFFu;
}

bool between(uint range, uint x) {
    uint a = range >> 8u, b = range & 0xFFu;
    return a <= b ? (x >= a && x < b) : (x >= a || x < b);
}

// The blend unit works on 5-bit red and blue and a 6-bit green lane.
uvec3 lanes(uint c) { return uvec3(c & 31u, (c >> 4u) & 62u, (c >> 10u) & 31u); }
const uvec3 Full = uvec3(31u, 63u, 31u);

void main() {
    int S = int(f.opt.x);
    ivec2 raw = ivec2(gl_FragCoord.xy), at = raw - ivec2(int(f.opt.w) * S, 0), px = floorDiv(at, S);
    Line l = f.lines[px.y];
    uint dispcnt = l.ctl.x;
    bool blank = (dispcnt & 0x80u) != 0u;   // forced blank; no early return, uam's code went on past one

    uint control = 0x3Fu, x = uint(clamp(px.x, 0, 239));   // windows that reach an edge go on past it
    if ((dispcnt & 0xE000u) != 0u) {
        if ((dispcnt & 0x10000u) != 0u && between(l.sel.x & 0xFFFFu, x)) control = l.ctl.w & 0x3Fu;
        else if ((dispcnt & 0x20000u) != 0u && between(l.sel.x >> 16u, x)) control = (l.ctl.w >> 8u) & 0x3Fu;
        else if ((dispcnt & 0x8000u) != 0u && f.opt.z != 0u && texelFetch(spriteWindow, raw, 0).r != 0u) control = (l.ctl.w >> 24u) & 0x3Fu;
        else control = (l.ctl.w >> 16u) & 0x3Fu;
    }

    uint sprite = (control & 0x10u) != 0u ? texelFetch(spriteLayer, raw, 0).r : 0u;
    bool pending = (sprite & 0x80000u) != 0u;
    uint spritePriority = (sprite >> 16u) & 3u;
    bool blended = (sprite & 0x40000u) != 0u;

    uint blend = l.ctl.y, mode = dispcnt & 7u, effect = (blend >> 6u) & 3u;
    uint backdrop = palette(l.sel.y, 0u);
    uint top = backdrop, under = backdrop, topLayer = 5u, underLayer = 5u, found = 0u;
    uint count = (l.sel.w >> 16u) & 7u;
    for (uint k = 0u; k <= count; ++k) {
        uint bg = (l.sel.w >> (k * 4u)) & 3u;
        // A sprite goes in front of backgrounds of its own priority.
        if (pending && (k == count || spritePriority <= (l.ctl.z >> (8u + bg * 2u) & 3u))) {
            pending = false;
            if (found == 0u) { top = sprite & 0x7FFFu; topLayer = 4u; }
            else { under = sprite & 0x7FFFu; underLayer = 4u; }
            ++found;
        }
        // The second layer only matters to alpha blending.
        if (found == 2u || (found == 1u && !(topLayer == 4u && blended) && !(effect == 1u && (blend & (1u << topLayer)) != 0u))) break;
        if (k == count) break;
        if ((control & (1u << bg)) == 0u) continue;
        uint c = mode >= 3u ? bitmapLayer(l, mode, px)
               : (mode == 0u || bg < 2u) ? textLayer(l, bg, floorDiv(at + ivec2(s16(l.shift[bg]), int(l.shift[bg]) >> 16), S), false) : affineLayer(l, bg, at, px);
        if (c == None) continue;
        if (found == 0u) { top = c; topLayer = bg; }
        else { under = c; underLayer = bg; }
        ++found;
        if (found == 2u) break;
    }

    uvec3 a = lanes(top);
    bool second = (blend & (0x100u << underLayer)) != 0u;
    bool first = (control & 0x20u) != 0u && (blend & (1u << topLayer)) != 0u;
    uint amount = min(l.ctl.z & 31u, 16u);
    if (second && ((topLayer == 4u && blended) || (first && effect == 1u))) {
        uint eva = min((blend >> 16u) & 31u, 16u), evb = min((blend >> 24u) & 31u, 16u);
        a = min((a * eva + lanes(under) * evb + 8u) >> 4u, Full);
    } else if (first && effect == 2u) {
        a += ((Full - a) * amount + 8u) >> 4u;
    } else if (first && effect == 3u) {
        a -= (a * amount + 7u) >> 4u;
    }
    a.g >>= 1u;
    colour = blank ? vec4(1.0) : vec4(vec3(a << 3u | a >> 2u) / 255.0, 1.0);
}
