#version 460
// The finished picture to the display image.
layout(std140, binding = 0) uniform Output {
    vec4 rect;     // origin of the picture on the display (xy), display pixels per texel (z), GBA pixels per texel (w)
    vec4 size;     // picture size in texels (xy), 1 / texture size (zw)
    vec4 look;     // GBA panel colours (x), pixel grid strength (y), texels per side without content (z)
} o;
layout(binding = 0) uniform sampler2D picture;
layout(location = 0) out vec4 colour;
void main() {
    vec2 t = (gl_FragCoord.xy - o.rect.xy) / o.rect.z;
    // Texels stay flat and only the display pixel that straddles an edge mixes
    // both sides, by coverage. The result does not depend on the internal scale.
    vec2 edge = floor(t + 0.5);
    vec2 s = edge + clamp((t - edge) * o.rect.z, -0.5, 0.5);
    vec2 lo = vec2(0.5 + o.look.z, 0.5), hi = o.size.xy - lo;
    vec3 c;
    float past = max(lo.x - 0.5 - t.x, t.x - hi.x - 0.5);
    if (o.look.z > 0.0 && past > 0.0) {
        // Nothing to show at the sides (menus, still pictures): their own edge, soft and dim.
        float unit = 1.0 / o.rect.w, dir = t.x < lo.x ? 1.0 : -1.0, edgeX = dir > 0.0 ? lo.x : hi.x;
        c = vec3(0.0);
        for (int j = -3; j <= 3; ++j)
            for (int i = 0; i < 6; ++i)
                c += textureLod(picture, clamp(vec2(edgeX + dir * (past * 0.5 + float(i) * 4.0 * unit), t.y + float(j) * 5.0 * unit), lo, hi) * o.size.zw, 0.0).rgb;
        c *= 0.5 / 42.0;
    } else {
        c = textureLod(picture, clamp(s, lo, hi) * o.size.zw, 0.0).rgb;
    }
    if (o.look.x > 0.5) {
        // The unlit AGB panel: strong gamma and channel crosstalk (Talarubi / byuu).
        vec3 p = c * c;
        p *= p;
        c = pow(vec3(dot(p, vec3(255.0, 50.0, 0.0)), dot(p, vec3(10.0, 230.0, 30.0)), dot(p, vec3(50.0, 10.0, 220.0))) / 255.0, vec3(1.0 / 2.2)) * (255.0 / 280.0);
    }
    if (o.look.y > 0.0) {
        vec2 line = clamp(fract(t * o.rect.w) * o.rect.z / o.rect.w, 0.0, 1.0);
        c *= mix(1.0 - o.look.y, 1.0, line.x * line.y);
    }
    colour = vec4(c, 1.0);
}
