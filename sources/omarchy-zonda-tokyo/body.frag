VARYING vec3 world;
VARYING vec3 turned;
VARYING vec2 spot;
VARYING vec2 kind;
VARYING vec3 own;

VARYING vec3 lampsA;
VARYING vec3 lampsB;
VARYING float shoulder;

// Whole numbers all the way: with sines two neighbours may not agree on a corner.
uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash(float n) { return float(scramble(uint(int(floor(n * 256.0 + 0.5))) + 0x9e3779b9u) >> 8) / 16777216.0; }
float hash2(vec2 p) { ivec2 i = ivec2(floor(p * 64.0 + 0.5)); return float(scramble(uint(i.x) + scramble(uint(i.y) + 0x3c6ef372u)) >> 8) / 16777216.0; }
// The corners of a cell of noise, from (0,0) by (1,0) and (0,1) to (1,1): thrown once
// for 64 by 64 cells and read from there, which costs far less than working them out.
vec4 corners(vec2 i) { return texture(dice, (mod(i, 64.0) + 0.5) / 64.0); }
float noise(vec2 p)
{
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    vec4 c = corners(i);
    c.xy = mix(c.xz, c.yw, f.x);
    return mix(c.x, c.y, f.y);
}
// The same along the lap, which ends where it began: `cells` of it make one.
float lapnoise(vec2 p, float cells)
{
    if (mod(cells, 64.0) == 0.0) return noise(p);
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    vec4 a = corners(vec2(mod(i.x, cells), i.y)), b = corners(vec2(mod(i.x + 1.0, cells), i.y));
    return mix(mix(a.x, b.x, f.x), mix(a.z, b.z, f.x), f.y);
}
// How loud the music is at t, from its lowest band (0) to its highest (1).
float heard(float t)
{
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i / 4][i % 4], spectrum[j / 4][j % 4], b - float(i));
}

// The hour: a pale morning on light themes, the night on dark ones.
vec3 low() { return mix(mix(hueD.rgb, hueB.rgb, 0.35) * 0.62 + ink.rgb * 0.06, mix(sky.rgb, vec3(1.0, 0.985, 0.95), 0.75), light); }
vec3 heaven(vec3 d)
{
    float up = clamp(d.y, 0.0, 1.0), near = 0.5 + 0.5 * dot(normalize(d.xz + 1e-4), normalize(sun.xz));
    vec3 dusk = mix(sky.rgb * 0.7 + hueA.rgb * 0.12, sky.rgb * 0.42 + hueA.rgb * 0.02, sqrt(up));
    dusk = mix(dusk, low(), exp(-up * mix(9.0, 5.0, near)) * (0.16 + 0.34 * near * near));
    vec3 day = mix(low(), mix(sky.rgb, mix(hueA.rgb, vec3(0.06, 0.20, 0.52), 0.55), 0.84), smoothstep(-0.02, 0.30, up) * (1.0 - 0.55 * near));
    return mix(dusk, day, light);
}
// Clouds drawn out by a long wind: x how thick, y how much light comes through.
vec2 clouds(vec3 d)
{
    vec2 q = d.xz / (0.16 + max(d.y, 0.0));
    q = vec2(q.x * 0.83 + q.y * 0.56, q.y * 0.83 - q.x * 0.56) + vec2(time * 0.012, time * 0.003);
    // Low over the horizon they are drawn as they are seen, rising to one side.
    float a = 0.0, b = 0.0, near = smoothstep(0.42, 0.10, d.y);
    if (near < 1.0) {
        float bend = noise(q * 0.45 + 3.0);
        a = noise(q * vec2(0.42, 1.25) + bend * 1.3);
        b = noise(q * vec2(0.95, 3.1) + bend * 2.2 + 9.0);
    }
    if (near > 0.0) {
        // Whole cells all around, so that there is no seam in it.
        float side = atan(d.z, d.x) / 6.2831853, e = (d.y - 0.14 * sin(side * 6.2831853 + 0.6)) * 24.0, by = time * 0.004;
        float w = lapnoise(vec2(side * 8.0 + by, e * 0.6 + 21.0), 8.0);
        a = mix(a, lapnoise(vec2(side * 13.0 + by, e) + w * 1.8 + 30.0, 13.0), near);
        b = mix(b, lapnoise(vec2(side * 30.0 + by, e * 2.9) + w * 2.6 + 40.0, 30.0), near);
    }
    float c = a * 0.64 + b * 0.36;
    return vec2(smoothstep(0.26, 0.70, c) * smoothstep(0.0, 0.05, d.y), smoothstep(0.36, 0.76, a * 0.45 + b * 0.55));
}
vec3 clouded(vec3 d, vec2 c)
{
    float near = 0.5 + 0.5 * dot(normalize(d.xz + 1e-4), normalize(sun.xz));
    vec3 dark = mix(sky.rgb * 0.62 + mix(hueA.rgb, hueC.rgb, 0.3) * 0.07, mix(sky.rgb, mix(hueA.rgb, vec3(0.05, 0.12, 0.36), 0.60), 0.72) * 0.74, light);
    vec3 pale = mix(mix(hueA.rgb, mix(hueB.rgb, hueD.rgb, 0.55), near) * 0.26 + ink.rgb * 0.05, vec3(0.94, 0.96, 0.97), light);
    return mix(heaven(d), mix(dark, pale, clamp(c.y * 1.05 + 0.75 * near * near - 0.16 - 0.5 * (1.0 - near) * d.y, 0.0, 1.0)), c.x * mix(0.74, 0.76, light));
}
vec3 sunshine() { return mix(mix(mix(hueA.rgb, hueC.rgb, 0.5), vec3(1.0), 0.55) * 0.34, vec3(1.32, 1.24, 1.12), light); }
vec3 shade(vec3 n)
{
    float up = 0.5 + 0.5 * n.y;
    vec3 night = mix(sky.rgb * 0.5 + mix(hueB.rgb, hueD.rgb, 0.5) * 0.08, sky.rgb * 0.6 + hueA.rgb * 0.10 + ink.rgb * 0.08, up);
    return mix(night, mix(vec3(0.33, 0.33, 0.32), vec3(0.50, 0.56, 0.66), up), light);
}

// The track. The car stands still at the origin and the road runs under it: `here`
// is how far along the lap it is, the bend of the road at that place, its slope and
// the car's own lane; `rise` the same for the climb, then the speed and the brakes.
const float LAP = 6144.0, GATE = 16.0;
float swing(float s) { float w = s * 6.2831853 / LAP; return 60.0 * sin(7.0 * w) + 14.0 * sin(17.0 * w + 1.3) + 3.0 * sin(31.0 * w + 4.1); }
float climb(float s) { float w = s * 6.2831853 / LAP; return 10.0 * sin(5.0 * w + 0.7) + 2.0 * sin(13.0 * w + 2.0); }
// Where the middle of the road lies x meters ahead of the car: aside, and up.
vec2 middle(float x) { return vec2(swing(here.x + x) - here.y - here.z * x - here.w, climb(here.x + x) - rise.x - rise.y * x); }

vec3 pick(float i) { int k = int(mod(i, 4.0)); return k == 0 ? hueA.rgb : k == 1 ? hueB.rgb : k == 2 ? hueC.rgb : mix(hueF.rgb, hueD.rgb, 0.25); }
// The gas in a tube: the theme's color without its grey.
// A theme without colors gets a softer white, or it would only glare.
vec3 gas(vec3 c)
{
    float most = max(max(c.r, max(c.g, c.b)), 0.05), hue = 1.0 - min(c.r, min(c.g, c.b)) / most;
    c /= most;
    return mix(pow(c, vec3(1.7)), c, 0.25) * mix(mix(0.78, 0.55, light), 1.0, smoothstep(0.04, 0.18, hue));
}
// The marks stand every 192 m, by turns with the torii.
float stands(float k) { return step(mod(k, 12.0), 0.5); }
vec3 tint(float k) { float b = mod(k, LAP / GATE) / 12.0; return gas(mix(pick(floor(b)), pick(floor(b) + 1.0), smoothstep(0.90, 1.0, fract(b)))); }
// The marks the road goes through turn about a hub above it, each a little ahead of
// the one before: a tunnel of them is a spiral. They swing around as the car passes.
// At any turn their strokes stay outside the walls: the road is never crossed.
const float HUB = 3.2, SIZE = 28.0 / 15.0;
vec2 wheel(float k, float x) { float a = turn + k * 0.16362462 - 1.1 * x / (abs(x) + 18.0); return vec2(cos(a), sin(a)); }
// The marks to pick up while someone plays, a place every 12 m: rows of six with a gap
// after them, some straight and some across the road. 99 where there is none.
const float COIN = 12.0;
float coin(float k)
{
    k = mod(k, LAP / COIN);
    float row = floor(k / 8.0), j = k - row * 8.0, from = floor(hash(row + 131.0) * 5.0) - 2.0, to = hash(row + 197.0) < 0.45 ? from : floor(hash(row + 251.0) * 5.0) - 2.0;
    return j > 5.5 || hash(row + 71.0) < 0.15 ? 99.0 : 1.9 * mix(from, to, smoothstep(0.0, 1.0, j / 5.0));
}
// Rings of light that the engine and the music send out along the track.
float wave(float x) { vec2 d = (abs(x) - waves.xz) / vec2(5.0, 7.0); return waves.y * exp(-d.x * d.x) + waves.w * exp(-d.y * d.y); }
// How bright the tubes burn x meters ahead: they wake as the car comes near and
// stay hot behind it.
float burning(float k, float x) { return 0.42 + (x > 0.0 ? 0.75 * exp(-x / 26.0) : 1.05 * exp(x / 42.0)) + 0.55 * heard(mod(k, 8.0) / 7.0) + 0.9 * wave(x) + 0.25 * nitro + 0.30 * kick; }
float power() { return mix(1.0, 0.60, light); }
// What the gates and the strips on the walls throw on a place.
vec3 neon(vec3 p, vec3 n)
{
    vec3 sum = vec3(0.0);
    float first = floor((here.x + p.x) / GATE) - 1.0;
    for (int i = 0; i < 4; ++i) {
        float k = first + float(i), on = stands(k);
        if (on < 0.5) continue;
        float x = k * GATE - here.x;
        vec3 way = vec3(x - p.x, 5.4 - p.y, clamp(p.z, -3.0, 3.0) * 0.6 + 2.6 * wheel(k, x).y - p.z);
        float d2 = dot(way, way);
        sum += tint(k) * burning(k, x) * (0.25 + 0.75 * max(dot(n, way / sqrt(d2)), 0.0)) / (1.0 + d2 * 0.030);
    }
    vec3 side = tint((here.x + p.x) / GATE) * (0.10 + 0.22 * abs(n.z)) * (0.8 + 0.8 * bass + 1.2 * wave(p.x));
    return (sum * 0.62 + side) * power();
}
// `lamps` is what neon() gives there: it changes so slowly that the corners know it.
vec3 lit(vec3 albedo, vec3 n, vec3 lamps) { return albedo * (sunshine() * max(dot(n, sun), 0.0) + shade(n) + lamps); }
// The street on both sides of the road: a house every 24 m and a sign every 12.
const float LOT = 24.0, SIGN = 12.0;
float side_(float s) { return s > 0.0 ? 0.25 : 0.5; }
// Now and then the houses are low, and the tower and the mountain show over them.
float open_(float x) { float b = mod(floor(x / 384.0), 8.0); return b == 1.0 || b == 5.0 || b == 6.0 ? 1.0 : 0.0; }
// How far from the middle of the road the front of a house is, and how high its roof. On
// the left there is room for the railway.
vec2 front(float k, float s)
{
    float n = mod(k, LAP / LOT) + side_(s), h = hash(n + 300.0);
    return vec2(15.0 + 3.0 * hash(n) + (s < 0.0 ? 3.5 : 0.0), mix(14.0 + 34.0 * h * h, 7.0 + 9.0 * h, open_(k * LOT + 1.0)));
}
// A sign that stands out of it: how high its foot is, how tall and how wide it is, its number.
vec4 board(float k, float s)
{
    float h = hash(mod(k, LAP / SIGN) + side_(s) + 900.0);
    return vec4(4.5 + 5.5 * fract(h * 57.3), 6.0 + 4.5 * fract(h * 211.7), 1.7 + 0.8 * fract(h * 91.3), h);
}
vec3 paint(float h) { return gas(pick(floor(fract(h * 13.7) * 4.0))); }
// What of it a ray meets that leaves p, z meters off the middle of the road: soft patches
// of the signs and the glow of the windows.
vec3 street(vec3 p, vec3 r, float z, float rough)
{
    float s = r.z < 0.0 ? -1.0 : 1.0, t = max(17.0 - s * z, 1.0) / max(abs(r.z), 0.03);
    if (t > 150.0) return vec3(0.0);
    float x = here.x + p.x + r.x * t, y = p.y + r.y * t, w = 0.9 + t * (0.02 + rough * 0.3);
    if (y > 40.0) return vec3(0.0);
    float k = floor(x / SIGN), u = (fract(x / SIGN) - 0.5) * SIGN;
    vec4 b = board(k, s);
    vec3 c = paint(b.w) * exp(-u * u / (w * w)) * smoothstep(b.x - w, b.x + w, y) * smoothstep(b.x + b.y + w, b.x + b.y - w, y) * 1.5 * min(1.0, 1.6 / w);
    c += mix(paint(b.w + 0.31), hueD.rgb, 0.5) * step(y, front(floor(x / LOT), s).y) * (0.05 + 0.09 * fract(floor(y / 3.1) * 0.37 + b.w * 5.0));
    return c * exp(-t * 0.009) * power();
}
// The marks near the car, one to a column: `lampN` has the light of each and how far
// ahead it stands, `poseN` its turn and the middle of the road there.
vec4 lamp(int i) { return i < 4 ? lamp0[i] : i < 8 ? lamp1[i - 4] : lamp2[i - 8]; }
vec4 pose(int i) { return i < 4 ? pose0[i] : i < 8 ? pose1[i - 4] : pose2[i - 8]; }
// Those that a ray from p meets, as light: two squares, one in the other.
vec3 portals(vec3 p, vec3 d, float rough)
{
    vec3 sum = vec3(0.0);
    float way = d.x < 0.0 ? -1.0 : 1.0, run = max(abs(d.x), 0.02), at_ = fract(here.x / GATE) + p.x / GATE;
    int first = int(way > 0.0 ? ceil(at_) : floor(at_)) + 5;
    for (int i = 0; i < 4; ++i) {
        int j = first + int(way) * i;
        if (j < 0 || j > 11) break;
        vec4 l = lamp(j);
        float t = abs(l.w - p.x) / run;
        if (t > 90.0) break;
        if (l.r + l.g + l.b <= 0.0) continue;
        vec4 w = pose(j);
        vec2 h = vec2(p.z + d.z * t, p.y + d.y * t) - w.zw - vec2(0.0, HUB);
        if (h.y < -HUB) continue;
        h = abs(vec2(h.x * w.x + h.y * w.y, h.y * w.x - h.x * w.y)) / SIZE;
        float c = max(h.x, h.y), wide = 0.55 + t * (0.012 + rough * 0.25) / run;
        vec2 e = (vec2(c) - vec2(7.0, 5.0)) / wide;
        sum += l.rgb * (exp(-e.x * e.x) + exp(-e.y * e.y)) * min(1.0, 0.9 / wide) * exp(-t * 0.018);
    }
    return sum;
}
// At night the clouds are too dark for the clear coat to show, and what the road
// mirrors is too faint for them.
#define CLOUDS (light > 0.02)
// How far the mirrored way turns from a pixel to the next: a tube thinner than that
// is drawn wider and dimmer, or the bends of the paint would break it into dots.
float foot;
// What the lacquer mirrors at p: the sky, the glow of the city, the gates and the
// strips of light as they go by, and the road below.
vec3 around(vec3 p, vec3 d, float rough)
{
    float soft = max(0.02 + rough * 0.4, foot);
    // Only the half that shows, and both where they meet.
    float mid_ = -here.w;
    vec3 c = vec3(0.0);
    if (d.y > -soft) {
        vec3 over = vec3(d.x, max(d.y, 0.0), d.z);
        c = (CLOUDS ? clouded(over, clouds(over)) : heaven(over)) * mix(0.8, 1.0, light);
        c += mix(gas(hueB.rgb), gas(hueA.rgb), 0.5 + 0.5 * d.z) * exp(-abs(d.y) * 11.0) * mix(0.30, 0.10, light) * (1.0 + bass);
        // The marks go by, and the walls.
        float wall = max(0.5, 7.5 + (d.z < 0.0 ? p.z - mid_ : mid_ - p.z)) / max(abs(d.z), 1e-3);
        float x = p.x + d.x * min(wall, 60.0), high = p.y + d.y * wall;
        c += portals(p, d, rough) * 0.90 * power();
        // The strips on the walls.
        float thin_ = 0.070 + wall * (0.010 + rough * 0.2), strip = max(thin_, wall * foot), upper = (high - 0.80) / strip, lower = (high - 0.42) / strip;
        c += tint((here.x + x) / GATE) * (thin_ / strip) * (exp(-upper * upper) * 1.3 + exp(-lower * lower) * (0.3 + 1.2 * bass)) * power() * exp(-wall * 0.02);
        // The signs and windows of the street, over the walls.
        if (high > 1.0) c += street(p, d, p.z - mid_, rough) * 0.9;
        if (d.y >= soft) return c;
    }
    // Wet asphalt, with the tubes along its edges and the car's own light.
    float down = min(abs(p.y) / max(-d.y, 1e-3), 200.0), side = p.z + d.z * down - mid_, ahead = p.x + d.x * down;
    vec3 ground = mix(mix(sky.rgb, ink.rgb, 0.08) * 0.30, mix(sky.rgb, vec3(0.10), 0.80) * 0.60, light);
    float edge = 0.10 + down * 0.05, broad = max(edge, down * foot), off = (abs(side) - 5.86) / broad;
    ground += tint((here.x + ahead) / GATE) * (edge / broad) * exp(-off * off) * 1.5 * power() * exp(-down * 0.05);
    ground += gas(hueA.rgb) * exp(-down * down * 1.6) * (0.10 + 0.35 * bass + 0.25 * nitro) * mix(1.0, 0.3, light);
    return mix(ground, c, smoothstep(-soft, soft, d.y));
}
// How much of the car a pixel covers: every edge is as soft as that.
float px;
float line(float d, float wide) { return 1.0 - smoothstep(wide, wide + px * 1.5, abs(d)); }
float inside(float d) { return 1.0 - smoothstep(-0.5, 0.5, d / px); }
// Twill: ribs on the slant, each crossed by its threads. Far off only their mean is left.
float weave(vec2 p)
{
    float q = (p.x + p.y) * 95.0, w = px * 134.0, rib = 0.5 + 0.5 * sin(q * 6.2832);
    float t = (p.x - p.y) * 190.0, thread = 0.80 + 0.20 * step(0.5, fract(t));
    rib = smoothstep(0.25, 0.75, rib) * mix(0.90, thread, smoothstep(0.6, 0.2, px * 268.0));
    return mix(0.45, rib, smoothstep(0.75, 0.25, w));
}
SHARED_VARS { float reach; };
void DIRECTIONAL_LIGHT() { SHARED.reach = SHADOW_CONTRIB; }
void AMBIENT_LIGHT() {}
void SPECULAR_LIGHT() {}

// How far a place (side given as z > 0) is out of the nearest lamp tube, and out of the web between the three.
vec2 pods(vec3 p)
{
    vec3 d = normalize(vec3(0.971, -0.198, -0.132)), a = p - vec3(1.935, 0.592, 0.797), b = p - vec3(1.980, 0.567, 0.625), c = p - vec3(2.075, 0.488, 0.709);
    float u = length(a - d * dot(a, d)) - 0.070, v = length(b - d * dot(b, d)) - 0.070, w = length(c - d * dot(c, d)) - 0.043;
    float k = 0.030, h = clamp(0.5 + 0.5 * (v - u) / k, 0.0, 1.0), m = mix(v, u, h) - k * h * (1.0 - h);
    h = clamp(0.5 + 0.5 * (w - m) / k, 0.0, 1.0);
    return vec2(min(min(u, v), w), mix(w, m, h) - k * h * (1.0 - h));
}
// The opening in the front wing behind the wheel, wide ahead and round behind.
float gill(vec3 p)
{
    float side = abs(p.z), t = clamp((p.x - 1.085) / 0.305, 0.0, 1.0);
    vec2 q = vec2(abs(p.x - 1.2375) - 0.1275, abs(side - mix(0.752, 0.757, t)) - mix(0.030, 0.108, sqrt(t)));
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - 0.022;
}
// A window with round corners.
float pane(vec2 p, vec2 half_, float r) { vec2 q = abs(p) - half_ + r; return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r; }
// Six-sided wire: 0 in the middle of a cell, 0.5 on the wire.
float comb(vec2 p)
{
    const vec2 s = vec2(1.0, 1.7320508);
    vec2 a = mod(p, s) - s * 0.5, b = mod(p + s * 0.5, s) - s * 0.5, q = abs(dot(a, a) < dot(b, b) ? a : b);
    return max(q.x, dot(q, s * 0.5));
}
void MAIN()
{
    px = max(length(dFdx(own)), length(dFdy(own))) + 1e-6;
    SHARED.reach = 1.0;
    {
        vec3 p = own;
        float side = abs(p.z);
        // The arches, and the cockpit with its open top.
        if (length(p.xy - vec2(1.365, 0.335)) < 0.372 && side > 0.80) discard;
        if (length(p.xy - vec2(-1.365, 0.355)) < 0.398 && side > 0.80) discard;
        // The tubes of the lamps go through the wing, and the tail has a face of its own.
        if (p.x > 1.6 && pods(vec3(p.xy, side)).x < -0.0015) discard;
        if (p.x < -1.86 && side < 0.846 && p.y < 0.748 - 0.046 * pow(max(0.0, (side - 0.808) / 0.050), 2.4)) discard;
        float bow = side / 0.648;
        if (p.y > 0.60 && p.x > -0.450 + 2.0 * side * side * side && side < mix(0.505, 0.655, smoothstep(0.50, 1.00, p.x)) && p.x < 1.488 - 0.484 * pow(bow, 2.83)) discard;
    }
    BASE_COLOR = vec4(1.0);
}
void POST_PROCESS()
{
    vec3 n = turned / max(length(turned), 1e-5), look = normalize(CAMERA_POSITION - world), p = own;
    bool facing = dot(n, look) >= 0.0;
    if (!facing) n = -n;
    int k = int(kind.x + 0.5);
    float reach = SHARED.reach, side = abs(p.z), gloss = 0.0, rough = 0.0, thin = 1.0, flake = 0.0;
    // The car is what it is under any theme: blue over bare carbon.
    const vec3 blue = vec3(0.010, 0.060, 0.560), red = vec3(0.60, 0.024, 0.016), hide = vec3(0.105, 0.165, 0.330);
    vec3 base = blue, glow = vec3(0.0);
    // Ribs that meet in an arrow along the middle.
    vec2 fibre = vec2(p.x, side);

    {
        gloss = 1.0;
        flake = 1.0;
        // The arrow on the bonnet, from the tip of the nose to the foot of the
        // screen; then the shoulders of the doors and the deck over the engine.
        // Each of its places is only worked out where it is.
        float edge = shoulder, black = max(inside(side - edge) * step(0.30, p.y), inside(p.y - 0.125));
        float vent = 0.0, low_ = 0.0, hid = 0.0, mouth = 0.0, frame = 0.0, rim_ = 0.0, hem = 0.0;
        bool nose = p.x > 1.55, flank = abs(p.x) < 1.06, tail = p.x < -1.68;
        if (nose) {
            // The post between the two halves of the grille.
            black = max(black, inside(side - 0.040) * step(2.0, p.x) * step(p.y, 0.40));
            // The mouth: wide at the splitter, with its ends leaning in.
            float brow = 0.300 - 0.045 * smoothstep(0.60, 0.86, side), jaw = max(p.y - brow, side - mix(0.880, 0.660, clamp((p.y - 0.13) / 0.16, 0.0, 1.0)));
            mouth = inside(jaw) * step(1.93, p.x);
            black = max(black, mouth);
            // The panel between the wheel and the end of the nose.
            vent = inside(max(max(p.y - 0.292, 0.125 - p.y), p.x - (1.985 + (p.y - 0.18) * 1.15))) * step(1.70, p.x) * step(0.82, side);
            // A black rim around the tubes of the lamps, and the web that joins them.
            vec2 pod = pods(vec3(p.xy, side));
            rim_ = inside(min(pod.x - 0.005, pod.y)) * step(1.6, p.x);
        }
        if (flank) {
            // The flank under the doors: from the front wheel up to the rear one.
            hem = 0.352 + 0.066 * smoothstep(0.95, 0.0, p.x) + 0.062 * smoothstep(0.05, -1.0, p.x);
            low_ = inside(p.y - hem) * step(-1.02, p.x) * step(p.x, 1.02) * step(0.5, side);
            black = max(black, low_);
        }
        if (tail) {
            // The tail is carbon from lamp to lamp, and under the wings behind the wheels.
            float aft = step(p.x, -1.70), panel = step(p.x, -1.86) * inside(max(p.y - 0.757, side - mix(0.862, 0.812, smoothstep(0.60, 0.75, p.y))));
            hid = aft * step(p.y, 0.757) * step(side, 0.80);
            black = max(black, max(max(panel, aft * inside(p.y - 0.597)), hid));
            if (panel > 0.5) fibre = p.zy;
        }
        if (low_ > 0.5 || vent > 0.5) fibre = p.xy;
        // The opening behind the wheel: a frame of carbon and six slats.
        bool vents = p.y > 0.6 && p.x > 0.9 && p.x < 1.50;
        float g = vents ? gill(p) : 1.0, open = inside(g);
        frame = inside(g - 0.020);
        vec3 carbon = vec3(0.0);
        if (max(max(black, vent), max(rim_, frame)) > 0.0) carbon = mix(vec3(0.010, 0.011, 0.014), vec3(0.060, 0.064, 0.078), weave(fibre));
        base = mix(base, carbon, max(black, vent));
        base *= 1.0 - 0.80 * inside(side - 0.040) * step(2.0, p.x) * step(p.y, 0.335);
        flake *= 1.0 - max(black, vent);
        gloss = mix(1.0, mix(0.55, 0.62, light), max(black, vent));
        gloss = mix(gloss, mix(0.45, 0.36, light), low_);
        // Behind the panels of the tail there is only the dark.
        base *= 1.0 - 0.9 * hid; gloss *= 1.0 - hid;
        if (low_ > 0.0) {
            // The hollow in the flank, with a lit edge where the skin turns in.
            float roofed = p.y - (0.400 + (p.x - 0.04) * 0.34 - 0.10 * smoothstep(-0.35, -0.75, p.x) * 0.3), front = p.x - (0.085 + 0.12 * (0.30 - p.y));
            float hollow = low_ * inside(max(roofed, front)) * step(0.175, p.y), deep = smoothstep(-0.85, 0.02, p.x);
            gloss *= 1.0 - 0.95 * hollow * deep;
            base *= 1.0 - 0.95 * hollow * deep;
            base += vec3(0.050, 0.055, 0.070) * line(max(roofed, front), 0.005) * low_ * step(0.175, p.y) * (0.35 + 0.65 * deep);
        }
        // A rim of bare cloth where the carbon ends on the bonnet.
        base *= 1.0 - 0.55 * line(side - edge, 0.0022) * step(0.5, p.y) * step(p.x, 2.2) * (1.0 - low_);
        if (p.x > 0.88 && p.x < 1.90 && p.y > 0.5) {
            // The seam around the drop that carries the badge.
            float u = clamp((p.x - 1.470) / 0.405, 0.0, 1.0), drop = side - 0.082 * pow(max(0.0, 1.0 - pow(u, 2.6)), 0.75);
            base *= 1.0 - 0.9 * inside(drop - 0.006) * step(1.48, p.x) * step(p.x, 1.885);
            // The dark channel at the foot of the screen.
            float bow = side / 0.648, foot = p.x - (1.488 - 0.484 * pow(bow, 2.83));
            float gutter = inside(foot - 0.055) * step(-0.02, foot) * step(0.6, p.y) * step(0.9, p.x) * step(side, 0.66);
            base *= 1.0 - 0.85 * gutter; gloss *= 1.0 - 0.6 * gutter;
        }
        if (vent > 0.0) {
            // Wire in the corners of the nose, under a bright strip.
            float wire = smoothstep(0.36, 0.45, comb(vec2(p.x * 0.7 + side, p.y) * vec2(62.0, 62.0))), fade = smoothstep(1.6, 0.6, px * 62.0);
            float net = vent * inside(p.y - 0.268) * inside(0.140 - p.y);
            base = mix(base, vec3(0.070, 0.074, 0.084) * mix(0.35, wire, fade), net);
            gloss *= 1.0 - net * (1.0 - 0.35 * wire * fade);
            base = mix(base, vec3(0.42), vent * line(p.y - 0.279, 0.0035));
        }
        base = mix(base, carbon * 0.8, rim_);
        flake *= 1.0 - rim_;
        gloss = mix(gloss, 0.45, rim_);
        if (mouth > 0.0) {
            // The grille: wire over the dark, left plain at its ends for the lamps.
            float wire = smoothstep(0.38, 0.45, comb(p.zy * vec2(46.0, 52.0))), net = mouth * step(0.045, side) * step(side, 0.640) * step(0.125, p.y);
            float fade = smoothstep(1.6, 0.6, px * 46.0);
            base = mix(base, vec3(0.055, 0.058, 0.066) * mix(0.30, wire, fade), net);
            gloss *= 1.0 - net * (1.0 - 0.35 * wire * fade);
            float plain = mouth * step(0.640, side);
            base = mix(base, vec3(0.006), plain); gloss = mix(gloss, 0.30, plain);
        }
        if (vents) {
            base = mix(base, carbon, frame); flake *= 1.0 - frame;
            float slat = smoothstep(0.62, 0.70, abs(fract(p.x * 22.0) - 0.5) * 2.0);
            base = mix(base, mix(vec3(0.004), carbon * 0.9, slat), open);
            gloss *= 1.0 - open * (1.0 - 0.4 * slat);
        }
        if (flank) {
            // Seams: the door, the post ahead of the rear wheel, the step of the deck.
            float seam = line(p.x + 0.090 + 0.05 * (side - 0.8), 0.0028) * step(hem, p.y) * step(0.62, side);
            seam = max(seam, line(p.x + 0.885, 0.0028) * low_);
            seam = max(seam, line(p.x - 1.020 + 0.10 * max(p.y - 0.55, 0.0), 0.0025) * step(0.70, side) * step(hem, p.y));
            seam = max(seam, line(p.y - hem, 0.0035) * step(-1.02, p.x) * step(p.x, 1.02) * step(0.8, side));
            seam = max(seam, line(p.x + 0.625 + 0.18 * (side - 0.55), 0.0060) * step(side, edge) * step(0.6, p.y));
            seam = max(seam, inside(length(p.xy - vec2(-0.085, 0.735)) - 0.010) * step(0.8, side));
            base *= 1.0 - 0.88 * seam;
            gloss *= 1.0 - seam;
            // The cap of the tank, on the right shoulder.
            float cap = length(p.xz - vec2(-0.226, 0.700)) - 0.034;
            if (p.y > 0.6 && cap < 0.02) { base = mix(base, vec3(0.55), inside(cap) * (1.0 - 0.8 * line(cap + 0.012, 0.002))); gloss = mix(gloss, 1.6, inside(cap)); flake *= 1.0 - inside(cap); }
        }
        // Its name, small, behind the door.
        vec2 name = vec2((p.z > 0.0 ? p.x + 0.95 : -0.71 - p.x) / 0.24, (p.y - 0.500) / 0.060);
        if (side > 0.8 && all(greaterThan(name, vec2(0.0))) && all(lessThan(name, vec2(1.0))))
            base = mix(base, vec3(0.70), textureLod(marks, vec2(name.x, 1.0 - name.y), max(0.0, log2(px * 2133.0))).a * 0.9);
        // The lips of the arches.
        float lip = min(length(p.xy - vec2(1.365, 0.335)) - 0.372, length(p.xy - vec2(-1.365, 0.355)) - 0.398);
        if (side > 0.80) base *= mix(0.30, 1.0, smoothstep(0.003, 0.010, lip));
        thin = 0.50 + 0.50 * smoothstep(0.10, 0.42, p.y);
        // Its inner side, seen through the cockpit.
        if (dot(turned, look) > 0.0) { base = vec3(0.012); gloss = 0.0; flake = 0.0; glow = vec3(0.0); }
    }
    // Neutral light, or the theme would dye the paint.
    vec3 key = sunshine(), fill = shade(n);
    key = mix(key, vec3(dot(key, vec3(0.30, 0.59, 0.11))) * vec3(1.03, 1.0, 0.95), 0.72);
    fill = mix(fill, vec3(dot(fill, vec3(0.30, 0.59, 0.11))) * vec3(0.97, 1.0, 1.05), 0.72);
    key *= mix(1.10, 0.85, light); fill *= mix(1.10, 0.90, light);
    float sunny = max(dot(n, sun), 0.0) * reach, face = max(dot(n, look), 0.0);
    vec3 col = base * (key * sunny + fill + (facing ? lampsA : lampsB)) * thin;
    // The metal in the paint: brighter where it is looked at straight, darker at the edge.
    col = mix(col, col * (0.30 + 0.72 * face) * (0.62 + 0.38 * smoothstep(-0.3, 0.7, n.y)) + vec3(0.022, 0.110, 0.600) * pow(max(dot(n, normalize(look + sun)), 0.0), 7.0) * key * reach * 0.60, flake);
    // Lacquer over all of it.
    float mirror = gloss * (0.040 + 0.62 * pow(1.0 - face, 5.0) + 0.045);
    vec3 r = reflect(-look, n), seen = vec3(0.0);
    foot = length(fwidth(r));
    if (gloss + flake > 0.004) seen = around(world, r, rough);
    seen = mix(seen, vec3(dot(seen, vec3(0.30, 0.59, 0.11))) * vec3(0.95, 1.0, 1.07), 0.68);
    seen /= 1.0 + seen * 0.22;
    // The clear coat keeps the shapes of the clouds: only what is bright shows.
    mirror += flake * (0.100 + 0.24 * pow(1.0 - face, 3.0)) * mix(1.0, 0.62, light);
    seen = mix(seen, seen * smoothstep(0.12, 0.95, dot(seen, vec3(0.30, 0.59, 0.11)) * mix(2.4, 1.0, light)) * 1.25, flake);
    col += seen * mirror * mix(1.7, 1.15, light) * mix(0.35, 1.0, thin);
    float hot = pow(max(dot(r, sun), 0.0), mix(900.0, 30.0, rough));
    col += sunshine() * hot * gloss * reach * mix(3.4, 0.35, rough);
    col += glow;
    // Upside down in the wet road: gone where it is far from it.
    col = min(col, vec3(flip < 0.0 ? 1.1 : 5.0));
    if (flip < 0.0) col *= 0.85 * exp(min(world.y, 0.0) * 0.9);
    COLOR_SUM = vec4(col, 1.0);
}
