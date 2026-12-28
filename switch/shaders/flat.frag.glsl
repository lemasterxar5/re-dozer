#version 460
//@PPU@
// Backgrounds, windows and colour effects above 1x when every layer is a text
// layer: they come ready from layers.frag, one texel per GBA pixel. The same
// rules as compose.frag, which does the pictures with anything else.
layout(binding = 0) uniform usampler2D spriteLayer;
layout(binding = 1) uniform usampler2D spriteWindow;
layout(binding = 2) uniform usampler2D layerSheet;
layout(location = 0) out vec4 colour;

bool between(uint range, uint x) {
    uint a = range >> 8u, b = range & 0xFFu;
    return a <= b ? (x >= a && x < b) : (x >= a || x < b);
}
uvec3 lanes(uint c) { return uvec3(c & 31u, (c >> 4u) & 62u, (c >> 10u) & 31u); }
const uvec3 Full = uvec3(31u, 63u, 31u);

void main() {
    ivec2 raw = ivec2(gl_FragCoord.xy), px = ivec2(floor(gl_FragCoord.xy * f.unit.x)) - ivec2(int(f.opt.w), 0);
    uvec4 ctl = f.lines[px.y].ctl, sel = f.lines[px.y].sel;
    uint control = 0x3Fu;
    if ((ctl.x & 0xE000u) != 0u) {
        uint x = uint(clamp(px.x, 0, 239));   // windows that reach an edge go on past it
        if ((ctl.x & 0x10000u) != 0u && between(sel.x & 0xFFFFu, x)) control = ctl.w & 0x3Fu;
        else if ((ctl.x & 0x20000u) != 0u && between(sel.x >> 16u, x)) control = (ctl.w >> 8u) & 0x3Fu;
        else if ((ctl.x & 0x8000u) != 0u && f.opt.z != 0u && texelFetch(spriteWindow, raw, 0).r != 0u) control = (ctl.w >> 24u) & 0x3Fu;
        else control = (ctl.w >> 16u) & 0x3Fu;
    }
    uint sprite = (control & 0x10u) != 0u ? texelFetch(spriteLayer, raw, 0).r : 0u;
    // Bits 15 and up: which layer it is (4 sprites, 5 backdrop).
    uint place = (sprite & 0x80000u) != 0u ? sprite >> 16u & 3u : 7u, own = sprite & 0x7FFFu | 4u << 15u;
    uint effect = ctl.y >> 6u & 3u, top = 0xFFFFFFFFu, under = 0xFFFFFFFFu, order = sel.w, count = order >> 16u & 7u;
    bool more = true;   // the second layer only matters to alpha blending
    for (uint k = 0u; k < count && more; ++k) {
        uint bg = order & 3u;
        order >>= 4u;
        if (place <= (ctl.z >> (8u + bg * 2u) & 3u)) {   // a sprite goes in front of backgrounds of its own priority
            place = 7u;
            if (top == 0xFFFFFFFFu) top = own, more = (sprite & 0x40000u) != 0u || (effect == 1u && (ctl.y & 16u) != 0u);
            else under = own, more = false;
        }
        if (more && (control >> bg & 1u) != 0u) {
            uint s = bg == 0u ? f.lines[px.y].shift.x : bg == 1u ? f.lines[px.y].shift.y : bg == 2u ? f.lines[px.y].shift.z : f.lines[px.y].shift.w;
            ivec2 q = ivec2(floor((gl_FragCoord.xy + vec2(float(s16(s)), float(int(s) >> 16))) * f.unit.x)) - ivec2(int(f.opt.w), 0);
            uint t = texelFetch(layerSheet, clamp(q + ivec2(48, 24), ivec2(0), ivec2(335, 223)) + ivec2(int(bg & 1u) * 336, int(bg >> 1u) * 224), 0).r;
            if ((t & 0x8000u) != 0u) {
                t = t & 0x7FFFu | bg << 15u;
                if (top == 0xFFFFFFFFu) top = t, more = effect == 1u && (ctl.y >> bg & 1u) != 0u;
                else under = t, more = false;
            }
        }
    }
    uint backdrop = sel.y >> 16u | 5u << 15u;
    if (place < 7u && more) {
        if (top == 0xFFFFFFFFu) top = own;
        else under = own;
    }
    if (top == 0xFFFFFFFFu) top = backdrop;
    if (under == 0xFFFFFFFFu) under = backdrop;

    uvec3 a = lanes(top);
    uint topLayer = top >> 15u, amount = min(ctl.z & 31u, 16u);
    bool second = (ctl.y >> (8u + (under >> 15u)) & 1u) != 0u, first = (control & 0x20u) != 0u && (ctl.y >> topLayer & 1u) != 0u;
    if (second && ((topLayer == 4u && (sprite & 0x40000u) != 0u) || (first && effect == 1u))) {
        uint eva = min((ctl.y >> 16u) & 31u, 16u), evb = min((ctl.y >> 24u) & 31u, 16u);
        a = min((a * eva + lanes(under) * evb + 8u) >> 4u, Full);
    } else if (first && effect == 2u) {
        a += ((Full - a) * amount + 8u) >> 4u;
    } else if (first && effect == 3u) {
        a -= (a * amount + 7u) >> 4u;
    }
    a.g >>= 1u;
    colour = (ctl.x & 0x80u) != 0u ? vec4(1.0) : vec4(vec3(a << 3u | a >> 2u) / 255.0, 1.0);
}
