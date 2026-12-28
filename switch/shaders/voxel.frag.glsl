#version 460
//@PPU@
// Voxel view: the level as a box seen from in front and a little above. Every
// opaque pixel of the block layer is a column from the glass (z = 0) to the back
// wall (z = f.eye.w); sprites are figures a few pixels thick. The plane z = 0
// keeps the original picture's place. What does not change with the camera was
// worked out before at one texel per GBA pixel; here each display pixel follows
// one ray, front to back, and stops as soon as its colour is known.
layout(binding = 0) uniform usampler2D spriteLayer;
layout(binding = 1) uniform usampler2D spriteWindow;
layout(binding = 2) uniform usampler2D layerSheet;
layout(binding = 3) uniform usampler2D relief;
layout(binding = 5) uniform usampler2D blockSheet;   // see reach.frag
layout(binding = 6) uniform usampler2D starts;       // see start.frag
layout(location = 0) out vec4 colour;

vec3 rgb(uint c) { return vec3(c & 31u, c >> 5u & 31u, c >> 10u & 31u) / 31.0; }
uint sheet(uint bg, vec2 q) {
    ivec2 p = clamp(ivec2(floor(q)), ivec2(-48, -24), ivec2(287, 199));
    return texelFetch(layerSheet, p + ivec2(48, 24) + ivec2(int(bg & 1u) * 336, int(bg >> 1u) * 224), 0).r;
}
uint block(ivec2 p) { return texelFetch(blockSheet, clamp(p, ivec2(-48, -24), ivec2(287, 199)) + ivec2(48, 24), 0).r; }
vec2 drift(uvec4 shift, uint bg) {
    uint s = bg == 0u ? shift.x : bg == 1u ? shift.y : bg == 2u ? shift.z : shift.w;
    return vec2(float(s16(s)), float(int(s) >> 16)) * f.unit.x;
}
uint spriteAt(vec2 p) {
    vec2 t = (p + vec2(f.unit.y, 0.0)) * f.unit.z;
    uint v = 0u;
    if (t.x >= 0.0 && t.y >= 0.0 && t.x < f.unit.w && t.y < 160.0 * f.unit.z) v = texelFetch(spriteLayer, ivec2(t), 0).r;
    return (v & 0x80000u) == 0u ? 0u : v;
}
uint reliefAt(vec2 p) {
    return texelFetch(relief, clamp(ivec2(floor(p)) + ivec2(int(f.opt.w), 0), ivec2(0), ivec2(int(f.wide.y) - 1, 159)), 0).r;
}
bool between(uint range, uint x) {
    uint a = range >> 8u, b = range & 0xFFu;
    return a <= b ? (x >= a && x < b) : (x >= a || x < b);
}
// The hardware's fades, on finished colours.
vec3 faded(vec3 c, uint blend, uint layer, uint amount, bool allowed) {
    uint effect = blend >> 6u & 3u;
    bool first = allowed && (blend >> layer & 1u) != 0u;
    if (first && effect >= 2u) {
        float k = float(min(amount, 16u)) / 16.0;
        c = effect == 2u ? c + (vec3(1.0) - c) * k : c * (1.0 - k);
    }
    return c;
}

#if defined(VOXEL_FRONT)
// Nothing but the fronts of blocks here.
void main() {
    vec2 p = gl_FragCoord.xy * f.unit.x - vec2(f.unit.y, 0.0);
    int y = int(floor(p.y));
    uint t = block(ivec2(floor(p + drift(f.lines[y].shift, f.vox.y))));
    colour = vec4(faded(rgb(t), f.lines[y].ctl.y, f.vox.y, f.lines[y].ctl.z & 31u, true), 1.0);
}
#elif defined(VOXEL_WALL)
// Nothing but the wall here, and shadows on it.
void main() {
    vec2 p = gl_FragCoord.xy * f.unit.x - vec2(f.unit.y, 0.0), slope = f.eye.xy + (p - vec2(120.0, 80.0)) * f.eye.z;
    int y = int(floor(p.y));
    uvec4 ctl = f.lines[y].ctl, sel = f.lines[y].sel, shift = f.lines[y].shift;
    float Depth = f.eye.w;
    uint t = block(ivec2(floor(p + drift(shift, f.vox.y) + slope * Depth))), layer = f.vox.y;
    bool wall = true, dark = (t >> 22u & 1u) != 0u;
    if ((t & 0x8000u) == 0u) {
        layer = 5u;
        if (f.back.x < 4u) t = sheet(f.back.x, p + slope * Depth + drift(shift, f.back.x)), layer = f.back.x;
        if ((t & 0x8000u) == 0u) wall = false, layer = 5u;
        if ((t & 0x8000u) == 0u && f.back.y < 4u) t = sheet(f.back.y, p + slope * (Depth + 26.0) + drift(shift, f.back.y)), layer = (t & 0x8000u) != 0u ? f.back.y : 5u;
        if ((t & 0x8000u) == 0u && f.back.z < 4u) t = sheet(f.back.z, p + slope * (Depth + 44.0) + drift(shift, f.back.z)), layer = (t & 0x8000u) != 0u ? f.back.z : 5u;
    }
    if (wall && !dark) {
        uint s = spriteAt(p + slope * Depth + Light * (Depth - 2.0));
        dark = s != 0u && (s >> 16u & 3u) <= f.vox.z;
    }
    vec3 c = rgb((t & 0x8000u) != 0u ? t : sel.y >> 16u) * (!wall ? 1.0 : dark ? 0.55 : 0.92);
    colour = vec4(faded(c, ctl.y, layer, ctl.z & 31u, true), 1.0);
}
#else
void main() {
    vec2 p = gl_FragCoord.xy * f.unit.x - vec2(f.unit.y, 0.0);   // GBA pixels
    ivec2 px = ivec2(floor(p));
    uvec4 ctl = f.lines[px.y].ctl, sel = f.lines[px.y].sel, shift = f.lines[px.y].shift;
    uint dispcnt = ctl.x, blend = ctl.y, amount = ctl.z & 31u, flags = f.back.w;

    uint control = 0x3Fu;
    if ((dispcnt & 0xE000u) != 0u) {
        uint wx = uint(clamp(px.x, 0, 239));
        if ((dispcnt & 0x10000u) != 0u && between(sel.x & 0xFFFFu, wx)) control = ctl.w & 0x3Fu;
        else if ((dispcnt & 0x20000u) != 0u && between(sel.x >> 16u, wx)) control = (ctl.w >> 8u) & 0x3Fu;
        else if ((dispcnt & 0x8000u) != 0u && f.opt.z != 0u && texelFetch(spriteWindow, ivec2(gl_FragCoord.xy), 0).r != 0u) control = (ctl.w >> 24u) & 0x3Fu;
        else control = (ctl.w >> 16u) & 0x3Fu;
    }
    bool effects = (control & 0x20u) != 0u, figures = (control & 0x10u) != 0u, alpha = (blend >> 6u & 3u) == 1u;
    float eva = float(min(blend >> 16u & 31u, 16u)) / 16.0, evb = float(min(blend >> 24u & 31u, 16u)) / 16.0;
    float Depth = f.eye.w, stand = Depth * 0.45;   // where things in empty cells begin
    vec2 slope = f.eye.xy + (p - vec2(120.0, 80.0)) * f.eye.z;
    uint blocks = f.vox.y, front = f.vox.z;

    vec3 c = vec3(0.0);
    uint layer = 5u, figure = 0u;
    {
        // Figures in front of everything, or else where their sides may be.
        float figureZ = 3000.0, bevel = 1.0;
        uint around = figures ? reliefAt(p) >> 4u : 8u;
        if (around < 8u) {
            for (int k = 0; k < 7; ++k) {
                vec2 at = p + slope * float(k - 1);
                uint t = spriteAt(at);
                if (t != 0u && (t >> 16u & 3u) <= front && (k == 0 || float(k) <= float(reliefAt(at) & 7u) * 1.7)) {
                    figure = t;
                    figureZ = float(k - 1);
                    bevel = k == 0 ? 1.0 + clamp((float(reliefAt(at + 1.0) & 7u) - float(reliefAt(at - 1.0) & 7u)) * 0.05, -0.12, 0.10) : 0.62;
                    break;
                }
            }
        }
#ifdef VOXEL_FLAT
        // Flat things on the glass: message boxes. The first one counts.
        uint pane = None, paneBg = 0u;
        for (uint k = 0u; k < (sel.w >> 16u & 7u) && pane == None; ++k) {
            uint bg = sel.w >> (k * 4u) & 3u, role = bg == 0u ? f.role.x : bg == 1u ? f.role.y : bg == 2u ? f.role.z : f.role.w;
            if (role != 1u) break;
            if ((control >> bg & 1u) == 0u) continue;
            paneBg = bg;
            if ((dispcnt & 7u) != 0u && bg >= 2u) {
                pane = affineLayer(f.lines[px.y], bg, ivec2(gl_FragCoord.xy) - ivec2(int(f.opt.w * f.opt.x), 0), px);
            } else {
                uint t = sheet(bg, p);
                if ((t & 0x8000u) != 0u) pane = t & 0x7FFFu;
            }
        }
        uint paneAt = ctl.z >> (8u + paneBg * 2u) & 3u;
        if (figure != 0u && (figure >> 16u & 3u) <= paneAt) pane = None;
        bool clearPane = alpha && effects && (blend >> paneBg & 1u) != 0u, sealed_ = pane != None && !clearPane;
#else
        const bool sealed_ = false;
#endif
        bool covered = sealed_ || figure != 0u && figureZ < 0.0 && (figure & 0x40000u) == 0u;   // nothing behind it shows
        if (!covered) {
            // From empty square to empty square until the ray meets a block.
            vec2 o = p + drift(shift, blocks), dir = vec2(abs(slope.x) < 1e-4 ? 1e-4 : slope.x, abs(slope.y) < 1e-4 ? 1e-4 : slope.y);
            vec2 inv = 1.0 / dir, ahead = vec2(dir.x > 0.0 ? 1.0 : 0.0, dir.y > 0.0 ? 1.0 : 0.0);
            ivec2 way = ivec2(dir.x > 0.0 ? 1 : -1, dir.y > 0.0 ? 1 : -1), cell = ivec2(floor(o));
            float z = 0.0, tone = 1.0, nearZ = 2000.0;
            uint above = 0u, came = 0u;   // 0 front, 1 top, 2 underneath, 3 and 4 the sides
            vec3 near_ = vec3(0.0);
            bool hit = false;
            uint start = (control >> blocks & 1u) != 0u ? texelFetch(starts, px + ivec2(int(f.opt.w), 0), 0).r & 127u : 127u;
            if (start < 127u) {
                z = start == 126u ? 0.0 : float(start) * 0.25;
                cell = ivec2(floor(o + dir * z));
                for (int k = 0; k < 40; ++k) {
                    uint t = block(cell);
                    int free = int(t >> 18u & 15u);
                    vec2 leave = (vec2(cell) + ahead * float(2 * free + 1) - float(free) - o) * inv;
                    float end = min(min(leave.x, leave.y), Depth);
                    bool solid = (t & 0x18000u) == 0x18000u;
                    if (solid || ((t & 0x20000u) != 0u && stand < end)) {
                        float from = solid ? 0.0 : stand;
                        nearZ = max(z, from);
                        uint face = z > from ? came : 0u;
                        uint shown = t;
                        if (face != 0u) {
                            // Sides show the drawing folded over the edge.
                            float in_ = mod(nearZ - from, 12.0);
                            int fold = int(in_ < 6.0 ? in_ : 11.99 - in_);
                            ivec2 inward = face == 1u ? ivec2(0, 1) : face == 2u ? ivec2(0, -1) : face == 3u ? ivec2(1, 0) : ivec2(-1, 0);
                            uint deeper = block(cell + inward * fold);
                            if (((deeper ^ t) & 0x18000u) == 0u) shown = deeper;
                            tone = face == 1u ? 1.12 : face == 2u ? 0.5 : face == 3u ? 0.78 : 0.66;
                        }
                        // In the shade: what stands off the wall by its own mark, tops as the air (or the thing) above them.
                        if (nearZ > 1.0 && ((face == 0u && (t >> 23u & 1u) != 0u) || (face == 1u && (above >> ((above & 0x20000u) != 0u ? 23u : 22u) & 1u) != 0u))) tone *= 0.6;
                        else if (face <= 1u && figures && nearZ > 4.0) {
                            // Figures on the floor and the things behind them.
                            uint s = spriteAt(p + slope * nearZ + Light * (nearZ - 2.0));
                            if (s != 0u && (s >> 16u & 3u) <= front) tone *= 0.6;
                        }
                        near_ = rgb(shown);
                        hit = true;
                        break;
                    }
                    if (end >= Depth) break;
                    z = end;
                    above = t;
                    ivec2 there = clamp(ivec2(floor(o + dir * z)), cell - free, cell + free);
                    if (leave.x < leave.y) { cell = ivec2(cell.x + way.x * (free + 1), there.y); came = way.x > 0 ? 3u : 4u; }
                    else { cell = ivec2(there.x, cell.y + way.y * (free + 1)); came = way.y > 0 ? 1u : 2u; }
                }
            }
            bool through = hit && alpha && effects && (blend >> blocks & 1u) != 0u;

            // The wall, or what lies beyond it.
            vec3 far = vec3(0.0);
            uint farLayer = 5u;
            if (!hit || through) {
                uint own = (control >> blocks & 1u) != 0u ? block(ivec2(floor(o + slope * Depth))) : 0u, t = 0u;
                bool wall = false;
                if ((own & 0x38000u) == 0x8000u) t = own, farLayer = blocks, wall = true;
                if ((t & 0x8000u) == 0u && f.back.x < 4u && (control >> f.back.x & 1u) != 0u) {
                    t = sheet(f.back.x, p + slope * Depth + drift(shift, f.back.x));
                    if ((t & 0x8000u) != 0u) farLayer = f.back.x, wall = true;
                }
                if ((t & 0x8000u) == 0u && f.back.y < 4u && (control >> f.back.y & 1u) != 0u) {
                    t = sheet(f.back.y, p + slope * (Depth + 26.0) + drift(shift, f.back.y));
                    if ((t & 0x8000u) != 0u) farLayer = f.back.y;
                }
                if ((t & 0x8000u) == 0u && f.back.z < 4u && (control >> f.back.z & 1u) != 0u) {
                    t = sheet(f.back.z, p + slope * (Depth + 44.0) + drift(shift, f.back.z));
                    if ((t & 0x8000u) != 0u) farLayer = f.back.z;
                }
                far = rgb((t & 0x8000u) != 0u ? t : sel.y >> 16u);
                if (wall && !hit) {
                    bool dark = (own >> 22u & 1u) != 0u;
                    if (!dark && figures) {
                        uint s = spriteAt(p + slope * Depth + Light * (Depth - 2.0));
                        dark = s != 0u && (s >> 16u & 3u) <= front;
                    }
                    tone = dark ? 0.55 : 0.92;
                }
            }
            layer = hit ? blocks : farLayer;
            vec3 lit = min((hit ? near_ : far) * tone, vec3(1.0));
            c = through && (blend >> (8u + farLayer) & 1u) != 0u ? min(lit * eva + far * evb, vec3(1.0)) : faded(lit, blend, layer, amount, effects);

            // Figures behind the block layer live next to the wall.
            if ((flags & 2u) != 0u && figures && figure == 0u) {
                for (int k = 0; k < 7; ++k) {
                    vec2 at = p + slope * (Depth - 8.0 + float(k));
                    uint t = spriteAt(at);
                    if (t != 0u && (t >> 16u & 3u) > front && (k == 0 || float(k) <= float(reliefAt(at) & 7u) * 1.7)) {
                        figure = t;
                        figureZ = Depth - 8.0 + float(k);
                        bevel = k == 0 ? 1.0 : 0.62;
                        break;
                    }
                }
            }
            if (figure != 0u && figureZ > nearZ) figure = 0u;
        }
        if (figure != 0u) {
            vec3 own = min(rgb(figure) * bevel, vec3(1.0));
            bool clear = (figure & 0x40000u) != 0u && (blend >> (8u + layer) & 1u) != 0u;
            c = clear ? min(own * eva + c * evb, vec3(1.0)) : faded(own, blend, 4u, amount, effects);
            layer = 4u;
        }
#ifdef VOXEL_FLAT
        if (pane != None) {
            vec3 own = rgb(pane);
            c = clearPane && (blend >> (8u + layer) & 1u) != 0u ? min(own * eva + c * evb, vec3(1.0)) : faded(own, blend, paneBg, amount, effects);
        }
#endif
    }
    colour = vec4((dispcnt & 0x80u) != 0u ? vec3(1.0) : c, 1.0);
}
#endif
