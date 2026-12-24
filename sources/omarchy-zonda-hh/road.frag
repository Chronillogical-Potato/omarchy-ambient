VARYING vec3 world;
VARYING vec3 turned;
VARYING vec2 at;
VARYING vec3 lamps;

// Whole numbers all the way: with sines two neighbours may not agree on a corner.
uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash(float n) { return float(scramble(uint(int(floor(n * 256.0 + 0.5))) + 0x9e3779b9u) >> 8) / 16777216.0; }
float hash2(vec2 p) { ivec2 i = ivec2(floor(p * 64.0 + 0.5)); return float(scramble(uint(i.x) + scramble(uint(i.y) + 0x3c6ef372u)) >> 8) / 16777216.0; }
// The corners of a cell of noise, from (0,0) by (1,0) and (0,1) to (1,1).
vec4 corners(vec2 i)
{
    uvec2 c = uvec2(ivec2(i)) * uvec2(0x8da6b343u, 0xd8163841u);
    uvec4 h = uvec4(c.x ^ c.y, (c.x + 0x8da6b343u) ^ c.y, c.x ^ (c.y + 0xd8163841u), (c.x + 0x8da6b343u) ^ (c.y + 0xd8163841u));
    h ^= h >> 15; h *= 0x7feb352du; h ^= h >> 14;
    return vec4(h >> 8) / 16777216.0;
}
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
// Gates stand every 48 m, or every 16 m where they make a tunnel.
bool tunnel(float k) { return hash(floor(mod(k, LAP / GATE) / 12.0) + 3.0) < 0.42; }
float stands(float k) { return tunnel(k) ? 1.0 : step(mod(k, 3.0), 0.5); }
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
SHARED_VARS { float reach; };
void DIRECTIONAL_LIGHT() { SHARED.reach = SHADOW_CONTRIB; }
void AMBIENT_LIGHT() {}
void SPECULAR_LIGHT() {}

float band(float d, float wide) { float a = fwidth(d) + 1e-4; return 1.0 - smoothstep(wide, wide + a * 1.5, abs(d)); }
void MAIN() { SHARED.reach = 1.0; BASE_COLOR = vec4(1.0); }
void POST_PROCESS()
{
    vec3 look = CAMERA_POSITION - world, n = vec3(0.0, 1.0, 0.0);
    float away = length(look), along = here.x + at.x, side = abs(at.y);
    look /= away;
    float fine = smoothstep(0.10, 0.02, fwidth(at.y)), hush = smoothstep(90.0, 20.0, away);
    // Asphalt, drawn out by the speed, darker where the tyres run.
    float grit = (fine > 0.0 ? mix(0.5, lapnoise(vec2(along * 1.3125, at.y * 46.0), 8064.0), fine) : 0.5) * 0.6 + (hush > 0.0 ? mix(0.5, lapnoise(vec2(along * 0.3515625, at.y * 9.0), 2160.0), hush) : 0.5) * 0.4;
    vec3 base = mix(mix(sky.rgb, ink.rgb, 0.08) * 0.42 + 0.004, mix(sky.rgb, vec3(0.055, 0.060, 0.075), 0.90) * 0.62, light) * (0.72 + 0.56 * grit);
    base *= 1.0 - 0.32 * exp(-(side - 1.6) * (side - 1.6) / 0.81);
    // It has rained: water stands in long shallow pools.
    float pool = smoothstep(0.34, 0.66, lapnoise(vec2(along * 0.044921875, at.y * 0.55 + 7.0), 276.0) * 0.65 + lapnoise(vec2(along * 0.169921875, at.y * 1.5), 1044.0) * 0.35);
    float face = max(look.y, 0.0), wet = mix(0.45, 1.0, pool), mirror = wet * mix(0.10, 0.80, pow(1.0 - face, 3.0));
    float x = at.x, k = along / GATE;
    vec3 tube = tint(k), glow = vec3(0.0);
    float near = 0.35 + 0.9 * exp(-x * x / 260.0) + 1.1 * wave(x) + 0.5 * nitro;
    // Kerbs in two colors, a tube along the inner edge of each, and the dashes between lanes.
    float kerb = band(side - 6.32, 0.36), stripe = smoothstep(-0.25, 0.25, sin(along * 6.2831853 / 6.0)) ;
    vec3 paint_ = mix(mix(ink.rgb, vec3(1.0), 0.5), gas(mix(hueF.rgb, hueB.rgb, 0.2)), mix(stripe, 0.5, smoothstep(0.6, 1.5, rise.z) * 0.5));
    base = mix(base, paint_ * mix(0.16, 0.45, light), kerb);
    glow += paint_ * kerb * 0.10 * near * power();
    float rail = side - 5.86, core = band(rail, 0.030);
    glow += tube * (core * 1.9 + exp(-abs(rail) * 7.0) * 0.22) * near * mix(1.0, 0.55, light);
    base *= 1.0 - 0.7 * light * core;
    float dash = band(side - 2.05, 0.050) * smoothstep(0.02, 0.10, abs(fract(along / 12.0) - 0.5) - 0.20);
    glow += mix(tube, ink.rgb, 0.35) * dash * (0.35 + 0.5 * near) * mix(1.0, 0.5, light);
    // Arrows down the middle: they run ahead of the car and point the way.
    float v = fract((along + side * 0.8) / 8.0 - time * 1.2) , arrow = smoothstep(0.80, 0.90, v) * smoothstep(1.0, 0.95, v) * step(side, 1.25) * smoothstep(3.0, 14.0, x) * exp(-max(x - 10.0, 0.0) / (28.0 + 40.0 * nitro));
    glow += tube * arrow * (0.5 + 0.9 * kick + 0.8 * nitro) * mix(0.8, 0.5, light);
    // The dark under the car, and its own light on the road around it.
    vec2 c = world.xz;
    float under = length(max(abs(c - vec2(0.05, 0.0)) - vec2(1.85, 0.72), 0.0)), dark = 1.0 - smoothstep(0.0, 0.42, under);
    float ao = 1.0 - 0.88 * dark;
    vec3 col = base * (sunshine() * sun.y * SHARED.reach + shade(n) + lamps * 1.2) * ao;
    vec3 halo = gas(hueA.rgb) * exp(-under * under * 3.2) * (0.34 + 0.9 * bass + 0.7 * nitro) * mix(0.55, 0.30, light);
    glow += halo * (0.35 + 0.65 * grit);
    vec2 q = vec2(c.x - 2.1, abs(c.y) - 0.70);
    float beam = q.x > 0.0 ? exp(-q.y * q.y / ((0.25 + q.x * 0.22) * (0.25 + q.x * 0.22))) * smoothstep(0.0, 0.9, q.x) / (1.0 + q.x * q.x * 0.020) : 0.0;
    glow += (base * 3.0 + 0.02) * vec3(1.0, 0.96, 0.90) * beam * mix(1.0, 0.10, light) * (1.0 + 0.6 * nitro);
    vec2 r2 = vec2((c.x + 2.9) * 0.55, c.y * 0.8);
    glow += (base * 2.0 + 0.015) * vec3(1.0, 0.05, 0.03) * exp(-dot(r2, r2)) * smoothstep(-1.5, -2.6, c.x) * (0.8 + 3.5 * rise.w) * mix(1.0, 0.4, light);
    col += glow;
    // Far off it goes over into the haze.
    col = mix(col, heaven(vec3(-look.x, 0.03, -look.z)), smoothstep(110.0, 255.0, away));
    COLOR_SUM = vec4(col, 1.0 - mirror * 0.62 * smoothstep(255.0, 60.0, away));
}
