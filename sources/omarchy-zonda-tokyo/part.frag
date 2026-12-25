VARYING vec3 world;
VARYING vec3 turned;
VARYING vec2 spot;
VARYING vec2 kind;
VARYING vec3 own;

VARYING vec3 lampsA;
VARYING vec3 lampsB;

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

    if (k == 1 || k == 21) {
        base = mix(vec3(0.010, 0.011, 0.014), vec3(0.060, 0.064, 0.078), weave(abs(n.z) > 0.7 ? p.xy : abs(n.x) > 0.8 ? p.zy : fibre));
        gloss = mix(0.40, 0.55, light) * max(smoothstep(0.05, 0.50, p.y), step(1.6, p.x)); thin = 0.40 + 0.60 * max(smoothstep(0.10, 0.50, p.y), step(1.6, p.x));
        if (k == 21) {
            // Two windows over the engine, five slots in each under wire, and the lid behind them.
            float t = clamp((-p.x - 0.55) / 0.46, 0.0, 1.0), far = mix(0.372, 0.238, t), mid = 0.5 * (0.050 + far);
            vec2 q = vec2(p.x + 0.775, side - mid);
            float win = pane(q, vec2(0.236, 0.5 * (far - 0.050)), 0.030);
            float slot = pane(vec2((fract((p.x + 1.000) / 0.0905) - 0.5) * 0.0905, side - mid), vec2(0.031, 0.5 * (far - 0.050) - 0.022), 0.026);
            float hole = inside(max(slot, abs(q.x) - 0.2262));
            float wire = smoothstep(0.36, 0.44, comb(vec2(p.x, p.z) * 105.0)), fade = smoothstep(1.4, 0.5, fwidth(p.x * 105.0));
            // What lies under it: bright trumpets and dark between them.
            vec2 e = p.xz + look.xz / max(look.y, 0.25) * -0.05;
            float pipe_ = abs(fract(e.x * 11.05 + 0.5) - 0.5) * 2.0, shine = smoothstep(0.95, 0.10, pipe_) * (0.45 + 0.55 * noise(e * vec2(14.0, 30.0)));
            vec3 engine = vec3(0.004) + vec3(0.42, 0.44, 0.48) * shine * smoothstep(0.30, 0.10, abs(abs(e.y) - 0.18));
            base = mix(base, mix(engine, vec3(0.05), mix(0.35, wire, fade)), hole);
            gloss *= 1.0 - 0.9 * hole;
            glow += mix(vec3(1.0, 0.35, 0.08), vec3(1.0), 0.1) * hole * shine * rev * 0.5;
            // The lid narrows to the tail.
            float lid = max(max(p.x + 1.065, -1.700 - p.x), side - mix(0.196, 0.112, clamp((-p.x - 1.065) / 0.635, 0.0, 1.0)));
            float cut = max(max(line(win, 0.0022), line(lid, 0.0022)), 0.0);
            base *= 1.0 - 0.85 * cut; gloss *= 1.0 - 0.8 * cut;
            // Rivets.
            float bolt = min(length(vec2(p.x + 0.505, side - 0.385)), length(vec2(p.x + 1.03, side - 0.215))) - 0.007;
            base = mix(base, vec3(0.6), inside(bolt));
        } else if (p.x < -1.79 && p.x > -2.07 && p.y > 0.94) {
            // Rivets along the blade.
            float bolt = length(vec2(abs(p.x + 1.935) - 0.095, abs(abs(p.z) - 0.40) - 0.20)) - 0.006;
            base = mix(base, vec3(0.6), inside(bolt));
        }
    }
    else if (k == 2) {
        base = vec3(0.026); rough = 0.5; gloss = 0.10;
        float r = spot.x / (rim + 0.052);
        base *= 1.0 + 0.6 * line((fract(r * 26.0) - 0.5) * 0.0135, 0.00135) * step(r, 0.97);
    }
    else if (k == 3) {
        // Dark spokes in a polished lip.
        float r = spot.x / rim, ring = smoothstep(0.955, 0.965, r);
        base = mix(vec3(0.036, 0.037, 0.041), vec3(0.26), ring); gloss = mix(0.55, 1.5, ring); rough = 0.10;
        gloss *= 1.0 - 0.75 * smoothstep(0.70, 0.80, r) * step(r, 0.955);
        base = mix(base, vec3(0.45), step(r, 0.205) * step(0.150, r));
        // Seven pairs of thin spokes: turning, they run into a disc, and the brakes show through it.
        float turn_ = spot.y / 6.2832 * 7.0, spoke = abs(abs(fract(turn_) - 0.5) / 7.0 * 6.2832 * r - mix(0.050, 0.105, smoothstep(0.25, 1.0, r)));
        float gap = step(0.27, r) * step(r, 0.925), open_ = gap * (0.30 + 0.62 * smoothstep(0.020, 0.115, spoke));
        vec3 disc = vec3(0.030) + vec3(1.0, 0.16, 0.02) * rise.w * mix(0.9, 0.5, light) * smoothstep(0.38, 0.50, r) * smoothstep(0.82, 0.74, r);
        base = mix(base, vec3(0.012), open_); gloss *= 1.0 - 0.7 * gap;
        glow += disc * open_;
        glow += tint(here.x / GATE) * ring * (0.18 + 0.9 * kick) * mix(0.8, 0.25, light);
    }
    else if (k == 4) { base = vec3(0.007); gloss = 0.02; rough = 0.6; }
    else if (k == 12) {
        // Seats: blue hide, quilted in diamonds, between black bolsters.
        float a = abs(spot.y - 0.5) * 2.0, pad = inside((a - 0.66 + 0.10 * smoothstep(0.7, 1.0, spot.x)) * 0.25);
        vec2 q = abs(fract(vec2(spot.x * 13.0 + spot.y * 7.0, spot.x * 13.0 - spot.y * 7.0)) - 0.5);
        float stitch = smoothstep(0.42, 0.49, max(q.x, q.y)) * smoothstep(0.52, 0.62, abs(spot.x - 0.62) + 0.45 * a);
        float disc_ = length(vec2((spot.x - 0.68) * 1.5, spot.y - 0.5)), ring = line((disc_ - 0.23) * 0.5, 0.002) + line((disc_ - 0.14) * 0.5, 0.002);
        pad *= smoothstep(0.86, 0.84, spot.x);
        base = mix(vec3(0.016, 0.017, 0.022), hide * (1.0 - 0.45 * stitch - 0.35 * min(ring, 1.0)), pad); gloss = 0.16; rough = 0.35;
    }
    else if (k == 23) { base = hide; gloss = 0.16; rough = 0.35; }
    else if (k == 24) { base = vec3(0.20, 0.062, 0.018) * (0.75 + 0.5 * noise(vec2(spot.y * 3.0, spot.x * 9.0))); gloss = 1.0; rough = 0.03; }
    else if (k == 5) { base = vec3(0.035); gloss = 0.7; rough = 0.06; }
    else if (k == 11) { base = vec3(0.30); gloss = 4.5; rough = 0.04; }
    else if (k == 22) { base = vec3(0.34, 0.35, 0.37); gloss = 3.6; rough = 0.08; }
    else if (k == 13) { base = mix(vec3(0.42, 0.10, 0.03), vec3(0.55, 0.36, 0.22), 0.5 + 0.5 * sin(spot.y * 22.0)); gloss = 1.4; glow += vec3(1.0, 0.42, 0.16) * (mix(0.22, 0.02, light) + rev * 0.6); }
    else if (k == 15) { base = vec3(0.10); gloss = 1.4; rough = 0.02; glow += vec3(1.0, 0.97, 0.92) * (1.5 * (1.0 - light) + 0.10 + rev * 1.5) * pow(max(dot(n, look), 0.0), 9.0); }
    else if (k == 19) {
        // The tubes: ribbed carbon over the lamp, dark and glossy in the bowl.
        float ribs = 0.5 + 0.5 * cos(spot.y * 6.2832 * 34.0);
        base = mix(vec3(0.008), vec3(0.052, 0.055, 0.066), ribs); gloss = mix(0.40, 0.55, light); rough = 0.05;
    }
    else if (k == 20) {
        // The round of the pipes: satin, a bright lip, and the dark behind them.
        float r = spot.x;
        float satin = step(0.1225, r), bright = step(0.1180, r) * (1.0 - satin);
        base = mix(mix(vec3(0.004), vec3(0.62), bright), vec3(0.070, 0.070, 0.066), satin);
        gloss = mix(mix(0.05, 3.2, bright), 1.25, satin); rough = mix(0.05, 0.10, satin);
        glow += vec3(1.0, 0.30, 0.08) * rev * 0.35 * step(r, 0.1180) * smoothstep(0.02, 0.10, r);
    }
    else if (k == 18) {
        // Clear glass over silver, with a ring of diodes.
        float r = spot.x / 0.046, dots = smoothstep(0.75, 0.3, length(vec2(fract(spot.y / 6.2832 * 26.0) - 0.5, (r - 0.86) * 4.2)) * 2.0);
        base = vec3(0.62) * (0.75 + 0.25 * sin(spot.y * 24.0) * step(r, 0.74)) + 0.35 * dots; gloss = 1.6; rough = 0.08;
        glow += vec3(1.0, 0.97, 0.92) * (0.10 + 0.5 * dots) * mix(0.45, 0.10, light);
    }
    else if (k == 25) {
        // The third light: eight cells behind red glass, a screw at each end.
        float u = p.z / 0.195, cell = pow(0.5 + 0.5 * cos((p.z - 0.0245) / 0.0490 * 6.2832), 2.0) * smoothstep(0.90, 0.84, abs(u));
        float grid = 0.80 + 0.20 * step(0.35, fract(p.z * 330.0)) * step(0.35, fract(p.y * 330.0));
        base = red * 0.45; gloss = 0.9;
        glow += mix(vec3(0.85, 0.030, 0.008), vec3(1.0, 0.24, 0.020), cell) * (0.42 + 1.0 * cell) * grid * (mix(0.75, 0.45, light) + rise.w * 2.2 + rev * 0.5);
        float screw = length(vec2(abs(p.z) - 0.182, p.y - 0.7655)) - 0.0042;
        base = mix(base, vec3(0.55), inside(screw)); glow *= 1.0 - inside(screw);
    }
    else if (k == 17) {
        // Carbon, glossy; six-sided wire with the engine's room behind it.
        base = mix(vec3(0.007, 0.009, 0.014), vec3(0.036, 0.043, 0.062), weave(p.zy)); gloss = mix(0.45, 0.42, light);
        // The windows: their inner ends lean away from the round, their outer ends close in.
        float slot = clamp((side - 0.13) / 0.47, 0.0, 1.0), top = mix(0.712, 0.682, slot), low_ = mix(0.470, 0.530, slot);
        float inner = sqrt(max(0.0, 0.0296 - (p.y - 0.608) * (p.y - 0.608)));
        vec2 q0 = vec2(max(inner + 0.012 - side, side - 0.602), max(p.y - top, low_ - p.y)) + 0.016;
        float edge = length(max(q0, 0.0)) + min(max(q0.x, q0.y), 0.0) - 0.016, back = inside(edge);
        vec2 q = p.zy + look.zy / min(look.x, -0.25) * 0.11;
        vec2 rod = vec2(abs(q.x), q.y) - vec2(0.200, 0.665), way = vec2(0.250, -0.120);
        float along = clamp(dot(rod, way) / dot(way, way), 0.0, 1.0), off = length(rod - way * along);
        vec3 room = vec3(0.010, 0.009, 0.009) * (0.5 + 1.5 * noise(q * 38.0));
        float coil = 0.5 + 0.5 * sin(along * 62.0 + rod.y * 40.0);
        room = mix(room, vec3(0.012, 0.150, 0.640) * (0.35 + 0.95 * coil), smoothstep(0.022, 0.016, off));
        vec2 rod2 = vec2(abs(q.x), q.y) - vec2(0.215, 0.575), way2 = vec2(0.150, -0.075);
        float along2 = clamp(dot(rod2, way2) / dot(way2, way2), 0.0, 1.0);
        room = mix(room, vec3(0.020, 0.300, 0.620) * 0.8, smoothstep(0.010, 0.006, length(rod2 - way2 * along2)));
        room = mix(room, vec3(0.50, 0.030, 0.022) * (0.6 + 0.4 * sin(length(vec2(abs(q.x) - 0.530, q.y - 0.560)) * 420.0)), smoothstep(0.029, 0.026, length(vec2(abs(q.x) - 0.528, q.y - 0.566))));
        room += vec3(1.0, 0.30, 0.08) * rev * 0.30 * smoothstep(0.35, 0.12, side);
        float wire = smoothstep(0.37, 0.45, comb(p.zy * vec2(62.0, 58.0))), fade = smoothstep(1.4, 0.5, fwidth(p.z * 62.0));
        base = mix(base, mix(room, vec3(0.085, 0.078, 0.066), mix(0.22, wire, fade)), back);
        gloss = mix(gloss, 0.6 * wire * fade, back);
        base *= 1.0 - 0.8 * line(edge, 0.004);
        // The place of the plate, with the name of the car on it.
        float plate = pane(vec2(p.z, p.y - 0.4335), vec2(0.258, 0.0225), 0.006);
        base = mix(base, vec3(0.006), inside(plate - 0.005)); gloss *= 1.0 - inside(plate - 0.005);
        base = mix(base, vec3(0.66, 0.66, 0.63), inside(plate));
        vec2 sign_ = vec2(p.z / 0.24 + 0.5, (p.y - 0.4115) / 0.044);
        if (all(greaterThan(sign_, vec2(0.0))) && all(lessThan(sign_, vec2(1.0)))) base = mix(base, vec3(0.012), texture(marks, vec2(sign_.x, 1.0 - sign_.y)).a);
        glow += vec3(0.66, 0.62, 0.52) * inside(plate) * dot(base, vec3(0.33)) * 0.35 * (1.0 - light);
        thin = 0.60 + 0.40 * smoothstep(0.30, 0.50, p.y);
    }
    else if (k == 16) {
        base = mix(vec3(0.010), vec3(0.070, 0.074, 0.088), weave(p.xz)); gloss = 0.9; rough = 0.02;
    }
    else if (k == 14) {
        // The oval, with a dark band across for the name.
        float d = length(vec2((p.x - 1.795) / 0.0235, p.z / 0.056));
        float dark = max(smoothstep(0.80, 0.84, d) * step(d, 0.92), step(abs(p.x - 1.795), 0.0035) * step(abs(p.z), 0.034) * step(0.3, abs(fract(p.z * 90.0) - 0.5) + 0.12));
        base = vec3(mix(0.62, 0.02, dark)); gloss = 0.9; rough = 0.08;
    }
    else if (k == 6) {
        // A silvered bowl cut in facets, alight at dusk.
        float r = spot.x / 0.041, sector = floor(spot.y / 6.2832 * 14.0), facet = hash(sector + floor(r * 3.0) * 17.0);
        n = normalize(n + 0.35 * (facet - 0.5) * vec3(sin(spot.y), cos(spot.y), 0.3));
        base = vec3(0.22 + 0.42 * facet); gloss = 1.4 + 2.6 * facet; rough = 0.10;
        glow += vec3(1.0, 0.96, 0.90) * (0.25 + 0.75 * facet) * (mix(1.15, 0.16, light) + rev * 1.8 + kick * 0.7) * (0.35 + 1.1 * smoothstep(0.55, 0.0, r));
    }
    else if (k == 7) { base = red * 0.3; gloss = 0.8; glow += red * (mix(1.1, 0.45, light) + rise.w * 2.6 + rev * 0.6); }
    else if (k == 9) { base = vec3(mix(0.006, 0.34, smoothstep(0.0350, 0.0358, spot.x) * smoothstep(0.0388, 0.0380, spot.x))); base *= mix(vec3(1.0), vec3(0.75, 0.62, 0.45), 0.5 + 0.5 * sin(spot.y * 2.0)); gloss = 0.35; rough = 0.25; glow += vec3(1.0, 0.45, 0.15) * rev * 1.3 * smoothstep(0.05, 0.03, spot.x); }
    else if (k == 10) { base = vec3(0.045) * (0.8 + 0.3 * sin(spot.x * 700.0)); gloss = 0.25; rough = 0.25; }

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
