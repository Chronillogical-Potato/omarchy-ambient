VARYING vec2 spot;
VARYING vec2 rolled;
// The theme's six colors, worked out once for the whole picture in plane.vert.
VARYING vec3 dye0;
VARYING vec3 dye1;
VARYING vec3 dye2;
VARYING vec3 dye3;
VARYING vec3 dye4;
VARYING vec3 dye5;

// How loud the music is at t, from its lowest band (0) to its highest (1).
float heard(float t)
{
    if (quiet > 0.5) return 0.0;
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i >> 2][i & 3], spectrum[j >> 2][j & 3], b - float(i));
}
vec3 hue_(int n) { n %= 6; return n < 3 ? (n == 0 ? dye0 : n == 1 ? dye1 : dye2) : n == 3 ? dye3 : n == 4 ? dye4 : dye5; }
uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash(int k, int n) { return float(scramble(uint(k % 768) * 8u + uint(n) + 0x3c6ef372u) >> 8) / 16777216.0; }
vec2 way_(float a) { return vec2(cos(a), sin(a)); }
vec2 turned(vec2 p, vec2 o) { return vec2(o.x * p.x - o.y * p.y, o.y * p.x + o.x * p.y); }
float box(vec2 p, float h) { vec2 q = abs(p) - h; return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0); }

// The way down is not straight.
vec2 way(float z) { float a = z * 0.0981748; return vec2(1.3 * sin(a * 3.0) + 0.7 * sin(a * 7.0 + 1.0), 0.9 * sin(a * 4.0 + 2.0) + 0.5 * sin(a * 9.0)); }

// What is the same all over a sheet. Time is the fourth dimension the cut moves along.
struct Sheet { vec2 turn; float loud; float w; vec4 of; };
Sheet sheet(int k)
{
    float a = hash(k, 0), b = hash(k, 1), w = time * 0.35 + a * 40.0, loud = heard(a); vec2 o = way_(a * 6.2831853); vec4 of = vec4(b, 0.0, 0.0, 0.0);
    if (cut_ < 0.5) {}
    else if (cut_ < 1.5) { o = way_(float(k % 768) * 0.3926991 + 0.12 * sin(w)); of = vec4(0.66 + 0.10 * loud, 0.42 + 0.12 * sin(w + b * 6.0), 0.40 + 0.10 * sin(w * 0.8), 0.0); }
    else if (cut_ < 2.5) { float n = 5.0 + floor(b * 5.0); of = vec4(n, 6.2831853 / n, 0.15 * sin(w), 0.0); }
    else if (cut_ < 3.5) {}
    else if (cut_ < 4.5) of.xy = way_(0.2618 * float(k & 3));
    else of = vec4(6.2831853 / (3.0 + floor(b * 4.0)), 0.2 * sin(w * 0.6), 0.32 + 0.07 * sin(w), 0.0);
    return Sheet(o, loud, w, of);
}
// How far p is into the paper of a sheet; below 0 it is cut out.
float paper(Sheet S, vec2 p)
{
    vec2 q = turned(p, S.turn); float w = S.w, loud = S.loud, f;
    if (cut_ < 0.5) {               // Coasts.
        float n = sin(q.x * 1.9 + w) * cos(q.y * 1.7 - w * 0.7) + 0.55 * sin(q.x * 3.7 - q.y * 2.3 + w * 1.1) + 0.30 * sin(q.y * 6.1 + q.x * 3.1 - w * 1.3);
        f = min((length(p) - 0.72 - 0.10 * loud) + 0.20 * n, 0.33 * (n + 0.55 - 0.35 * loud));
    } else if (cut_ < 1.5) {        // Squares in squares, each turned a little more.
        vec2 g = abs(q); f = min(box(q, S.of.x), box(g - 1.72, S.of.y)); f = min(f, box(vec2(max(g.x, g.y) - 1.62, min(g.x, g.y)), S.of.z)) - 0.02;
    } else if (cut_ < 2.5) {        // Flowers.
        float r = length(p), t = atan(q.y, q.x) + S.of.z, s = S.of.y;
        f = (r - 0.78 - 0.17 * cos(t * S.of.x) - 0.10 * loud) * 0.75; float m = mod(t + s, s) - s * 0.5; vec2 o = r * way_(m);
        f = min(f, length((o - vec2(1.42, 0.0)) * vec2(0.8, 1.15)) - 0.26 - 0.05 * sin(w + r)); m = mod(t + s * 0.5, s) - s * 0.5; o = r * way_(m); f = min(f, length((o - vec2(2.25, 0.0)) * vec2(0.7, 1.0)) - 0.46 - 0.08 * loud);
    } else if (cut_ < 3.5) {        // Waves.
        float y = q.y + 0.30 * sin(q.x * 1.6 + w) + 0.12 * sin(q.x * 3.9 - w * 1.4), s = abs(fract(y * 0.62 + S.of.x) - 0.5) / 0.62;
        f = min((length(p * vec2(0.85, 1.0)) - 0.68 - 0.1 * loud) * 0.8, (s - 0.30 - 0.12 * sin(q.x * 0.9 + w * 0.8) - 0.08 * loud) * 0.75);
    } else if (cut_ < 4.5) {        // Honeycomb, with cells that open and close.
        vec2 g = q * 1.05, h = vec2(1.0, 1.7320508), u = mod(g, h) - h * 0.5, v = mod(g - h * 0.5, h) - h * 0.5, c = dot(u, u) < dot(v, v) ? u : v, id = g - c; c = abs(c);
        float d = max(dot(c, vec2(0.5, 0.8660254)), c.x); f = (d - 0.37 - 0.09 * sin(id.x * 2.1 + id.y * 1.3 + w)) / 1.05;
        c = abs(turned(p, S.of.xy)); f = min(f, max(dot(c, vec2(0.5, 0.8660254)), c.x) - 0.70 - 0.08 * loud);
    } else {                        // Splinters.
        float s = S.of.x, m = abs(mod(atan(q.y, q.x) + S.of.y, s) - s * 0.5); vec2 o = length(p) * way_(m), g = o - vec2(1.70, 0.0);
        f = min(dot(o, vec2(0.7619393, 0.6476484)) - 0.72 - 0.08 * loud, max(abs(dot(g, vec2(0.5299989, 0.8479983))), abs(dot(g, vec2(0.8192319, -0.5734623)))) - S.of.z);
        f = min(f, abs(dot(o - vec2(2.9, 0.5), vec2(0.5144958, 0.8574929))) - 0.22);
    }
    return f;
}
// Every third sheet has the mark in its window.
bool marked(int k) { return (k % 768) % 3 == 1; }
vec2 swing(int k) { return way_(0.25 * sin(time * 0.3 + float(k % 768))); }
float mark(vec2 p, vec2 o)
{
    const float s = 0.60; p = turned(p, o); float out_ = max(abs(p.x), abs(p.y)) - s * 1.25; if (out_ > 0.0) return -out_ - 0.04;
    return (0.5 - texture(outline, p / (s * 3.3333333) + 0.5).r) * (8.0 * s / 7.5);
}

const float FIELD = 0.56;
const vec2 L = vec2(-0.5523448, 0.8336158);

void MAIN()
{
    vec3 c = vec3(0.0); float left = 1.0; vec2 here = way(fall); int k0 = int(ceil(fall + 0.04));
    // No sheet gets deeper by more than this for each step along it, whatever it is cut into.
    float slope = cut_ < 0.5 ? 2.60 : cut_ < 1.5 ? 1.40 : cut_ < 2.5 ? 1.80 : cut_ < 3.5 ? 1.60 : cut_ < 4.5 ? 1.50 : 1.60;
    vec2 ray = turned(spot * FIELD + lean * 0.30, rolled); float reach = length(ray);
    vec3 haze = mix(hue_(k0 + 9), mix(vec3(1.0), sky.rgb, light), 0.35) * (0.95 + 0.5 * bass);
    for (int i = 0; i < 11; ++i) {
        int k = k0 + i;
        if (side_ > 0.5 ? float(k) < border : float(k) >= border) continue;
        float z = float(k) - fall; vec2 p = ray * z + (here - way(float(k))) * (smoothstep(0.0, 2.5, z) * 0.28);
        float px = grain * FIELD * z, near = smoothstep(0.04, 0.24, z), wide = 0.055 * (2.4 + z), run = max(reach * wide, 1e-4);
        Sheet S = sheet(k); bool mk = marked(k); vec2 swung = mk ? swing(k) : vec2(1.0, 0.0);
        float f0 = paper(S, p), m = mk ? mark(p, swung) : -1.0;
        // Well inside a hole, further than its walls reach, there is nothing of this sheet.
        if (f0 < -(run + px) * slope && m < -(run * 1.15 + px * 1.5)) continue;
        // Only by its edges does it matter which way they run.
        float steep = 1.0, f = f0; vec2 out_ = vec2(1.0, 0.0);
        if (near < 0.999 || f0 < (0.138 + px) * slope) {
            float e = max(px, 0.004); vec2 g = vec2(paper(S, p + vec2(e, 0.0)) - f0, paper(S, p + vec2(0.0, e)) - f0) / e;
            steep = max(length(g), 0.25); f = f0 / steep; out_ = g / max(length(g), 1e-4);
        }
        vec3 hue = hue_(k), own = hue_(k % 6 + 2); float loud = S.loud;
        // Light comes up from the deep, and the music with it. A veil of air is on what is far.
        float deep = z * 0.1, glow = 1.0 + 0.85 * loud, air = 1.0 - exp(-deep * deep * 1.5);
        float in_ = clamp(f / px + 0.5, 0.0, 1.0) * near, on = m > -0.5 ? clamp(m / px + 0.5, 0.0, 1.0) * near : 0.0;
        if (in_ > 0.0 || on > 0.0) {
            // What casts a shadow on it is the sheet above.
            float shade = 0.0;
            if (z > 1.0) {
                vec2 up = ray * z + (here - way(float(k - 1))) * (smoothstep(0.0, 2.5, z - 1.0) * 0.28);
                shade = smoothstep(-0.05, 0.42, paper(sheet(k - 1), up + L * 0.34));
                if (marked(k - 1)) shade = max(shade, smoothstep(-0.02, 0.16, mark(up + L * 0.30, swing(k - 1))));
            }
            // The mark is of the other color, and lit.
            if (on > 0.0) { vec3 lit = mix(mix(own, vec3(1.0), 0.30) * (1.0 + 0.6 * loud + 0.3 * kick), mix(ink.rgb, own, 0.30), light); lit *= 1.0 - 0.35 * shade; lit += smoothstep(0.03, 0.0, m) * 0.12; c += left * lit * on; left *= 1.0 - on; }
            if (in_ > 0.0) {
                // Its face: the paper, brighter to its cut edges on the side of the light, with a thin line of another color along them.
                float a = hash(k, 2), grainy = 0.97 + 0.05 * sin(p.x * 31.0 + a * 9.0) * sin(p.y * 27.0 - a * 7.0), bevel = smoothstep(0.075, 0.0, f) * dot(-out_, L), line = smoothstep(0.020 + px, 0.020, abs(f - 0.115));
                vec3 face = hue * (0.80 + 0.12 * a) * grainy * glow; face = mix(face, own * glow, line * 0.85); face *= 1.0 - mix(0.62, 0.34, light) * shade; face += mix(hue, vec3(1.0), 0.45) * max(bevel, 0.0) * 0.55 * (1.0 - light * 0.4); face *= 1.0 + min(bevel, 0.0) * 0.35;
                if (wave < 16.0) { float w = (z - wave * 5.0) * 1.1; face = mix(face, mix(own, vec3(1.0), 0.45) * 1.35, exp(-w * w - wave * 0.5) * 0.8); }
                c += left * mix(face, haze, air) * in_; left *= 1.0 - in_;
            }
            if (left < 0.01) break;
        }
        // Its thickness: what is seen of the sides of the cut.
        // The nearer it is the finer the steps, so that no corner looks like a saw.
        float wall = 0.0; int steps = int(mix(80.0, 7.0, smoothstep(0.3, 3.5, z)));
        // Far from any edge there is nothing to look for, so it goes there at once.
        float least = 1.0 / float(steps), part = 0.0, off = min(-f0, -m);
        for (int j = 1; j <= steps && left > 0.01 && wall < near - 0.001 && part < 0.999; ++j) {
            part += max(least, off * 0.35 / run); if (part > 1.0 + least) break; part = min(part, 1.0);
            vec2 q = p + ray * (wide * part); float there = paper(S, q), sign_ = m > -0.9 ? mark(q, swung) : -1.0, s = clamp(there / steep / px + 0.5, 0.0, 1.0), t = clamp(sign_ / px + 0.5, 0.0, 1.0), sum = max(s, t) * near; off = min(-there, -sign_);
            if (sum > wall) { float day = 0.42 + 0.30 * max(dot(out_, L), 0.0) - 0.15 * part, x = (sum - wall) / max(1.0 - wall, 0.01); vec3 one = mix(s >= t ? hue : own, vec3(1.0), 0.05) * day * glow; one = mix(one, mix(one, hue, 0.4), light); c += left * mix(one, haze, air) * x; left *= 1.0 - x; wall = sum; }
        }
        if (left < 0.01) break;
    }
    if (side_ > 0.5 || moving < 0.5) { vec3 end = mix(hue_(k0 + 9), mix(vec3(1.0), sky.rgb, light), 0.55) * (1.05 + 0.6 * bass); FRAGCOLOR = vec4(c + left * end, 1.0); }
    else { if (left > 0.99) discard; FRAGCOLOR = vec4(c / (1.0 - left), 1.0 - left); }
}
