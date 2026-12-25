VARYING vec3 way;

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
// A torii stands every 192 m; nothing turns over this road.
float stands(float k) { return step(abs(mod(k, 12.0) - 6.0), 0.5); }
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
// The town on the horizon in two rows, with the tall needle among it. a is a turn around
// the horizon, e the height over it.
vec4 town(float a, float e, float soft)
{
    vec3 col = vec3(0.0);
    float cover = 0.0, part = fract(a / 6.2831853);
    vec3 haze = heaven(vec3(cos(a), 0.04, sin(a)));
    for (int i = 0; i < 2; ++i) {
        float many = i == 0 ? 448.0 : 320.0, u = part * many, id = floor(u), x = abs(fract(u) - 0.5);
        vec4 h = corners(vec2(id, 5.0 + floor(id / 64.0) * 3.0 + float(i) * 31.0));
        float tall = 0.012 + (i == 0 ? 0.085 : 0.060) * h.x * h.x + heard(mod(id, 16.0) / 15.0) * 0.010 * h.y, px = soft * many * 0.16;
        float in_ = smoothstep(px, -px, x - 0.30 - 0.19 * h.y) * smoothstep(soft, -soft, e - tall);
        if (in_ <= 0.0) continue;
        vec2 g = vec2((fract(u) - 0.5) * 9.0, e * many * 1.5);
        float lamp = step(0.62, corners(floor(g) + vec2(id * 13.0, 9.0)).x) * smoothstep(0.55, 0.22, soft * many * 1.5);
        vec3 c = mix(sky.rgb * 0.24 + hueA.rgb * 0.010, mix(sky.rgb, hueA.rgb, 0.25) * 0.62, light) + mix(mix(hueD.rgb, vec3(1.0, 0.85, 0.6), 0.5), gas(pick(floor(h.z * 4.0))), 0.35) * lamp * mix(0.26, 0.06, light);
        c = mix(c, haze, (i == 0 ? 0.50 : 0.18) + 0.3 * exp(-e * 45.0));
        col = mix(col, c, in_); cover = max(cover, in_);
    }
    // The needle, three legs run together into a mast with two rings.
    float n = abs(a - 0.235), wide_ = 0.0100 * pow(max(1.0 - e / 0.40, 0.0), 0.75) + 0.0012 + 0.0065 * smoothstep(0.008, 0.004, abs(e - 0.235)) + 0.0045 * smoothstep(0.006, 0.003, abs(e - 0.292));
    if (n < 0.03 && e < 0.42) {
        float in_ = smoothstep(soft, -soft, n - wide_), web = 0.55 + 0.45 * sin(e * 900.0 + a * 700.0) * smoothstep(0.004, 0.001, soft);
        vec3 tube = gas(mix(hueC.rgb, hueB.rgb, 0.5 + 0.5 * sin(time * 0.2)));
        vec3 c = mix(sky.rgb * 0.3, sky.rgb * 0.8, light) + tube * (0.30 * web + 0.9 * pow(0.5 + 0.5 * sin(e * 26.0 - time * 1.4), 8.0) + step(0.0062, wide_ - 0.0100 * pow(max(1.0 - e / 0.40, 0.0), 0.75)) * 0.6);
        col = mix(col, c, in_ * (1.0 - cover)); cover = max(cover, in_);
    }
    return vec4(col, cover);
}
// Fuji, far behind it: how high its slope is at x turns from its middle.
float fuji(float x) { x = abs(x) / 0.52; return x > 1.0 ? 0.0 : 0.225 * min(pow(1.0 - x, 2.1) * 1.22, 1.0 + 0.012 * sin(x * 120.0)); }
// The streets below the road: a grid of lamps, and cars that go along them.
vec3 streets(vec3 d, float fine_)
{
    float far = (CAMERA_POSITION.y + 34.0 + rise.x) / max(-d.y, 1e-3);
    vec2 p = vec2(gone.x, gone.y) + d.xz * far, g = abs(fract(p / vec2(48.0, 40.0)) - 0.5) * vec2(48.0, 40.0);
    float w = 1.2 + far * fine_ * 2.0, blocks = corners(floor(p / vec2(48.0, 40.0))).x;
    vec3 c = mix(sky.rgb * 0.16, sky.rgb * 0.50, light), a = gas(mix(hueD.rgb, hueF.rgb, 0.3)), b = gas(mix(hueB.rgb, hueA.rgb, blocks));
    c += (a * exp(-g.x * g.x / (w * w * 9.0)) * (0.35 + 0.65 * step(0.6, fract(p.y / 11.0 - time * 0.8))) + b * exp(-g.y * g.y / (w * w * 9.0)) * 0.7) * mix(0.30, 0.10, light) * min(1.0, 2.0 / w);
    c += b * 0.05 * blocks * mix(1.0, 0.3, light);
    return mix(c, heaven(vec3(d.x, 0.03, d.z)), smoothstep(150.0, 900.0, far));
}
void MAIN()
{
    // The road turns and climbs, so the world turns around it.
    vec3 d = normalize(way), col;
    float soft = fwidth(d.y) + 1e-5, turned_ = atan(here.z), c = cos(turned_), s = sin(turned_);
    d = normalize(vec3(d.x * c - d.z * s, d.y + rise.y * d.x, d.z * c + d.x * s));
    float a = atan(d.z, d.x), fine_ = fwidth(d.y);
    if (d.y < -soft) { FRAGCOLOR = vec4(streets(d, fine_), 1.0); return; }
    float e = max(d.y, 0.0), f = a + 0.07, m = fuji(f), near = 0.5 + 0.5 * cos(f);
    vec4 t = e < 0.42 ? town(a, e, soft) : vec4(0.0);
    col = t.rgb;
    if (t.a < 0.999) {
        // Low clouds, lit from below by the town.
        float cloud = d.y < 0.75 ? lapnoise(vec2(a / 6.2831853 * 64.0 + time * 0.01, e * 13.0), 64.0) * 0.6 + lapnoise(vec2(a / 6.2831853 * 192.0 - time * 0.02, e * 34.0 + 9.0), 192.0) * 0.4 : 0.5;
        vec3 air = heaven(d);
        air = mix(air, mix(air * 0.7, mix(hueB.rgb, hueA.rgb, 0.5 + 0.5 * sin(a * 2.0)) * 0.36, 0.55), smoothstep(0.42, 0.80, cloud) * exp(-e * 2.4) * mix(0.75, 0.25, light));
        // A great moon stands behind the mountain.
        vec2 q = vec2(f + 0.20, e - 0.25) / 0.085;
        float r = length(q), g = soft / 0.105;
        air += mix(hueD.rgb, vec3(1.0, 0.88, 0.76), 0.65) * (smoothstep(1.0 + g, 1.0 - g, r) * (0.62 + 0.14 * cloud) + exp(-max(r - 1.0, 0.0) * 1.9) * 0.10) * mix(0.95, 0.30, light);
        if (e < m + soft) {
            // Snow down to a ragged line, and the haze of the plain around its foot.
            float fan = f / (0.27 - e), ridge = noise(vec2(fan * 7.0 + 40.0, e * 9.0)) * 0.65 + noise(vec2(fan * 19.0 + 80.0, e * 16.0)) * 0.35, line_ = 0.088 + 0.075 * ridge;
            vec3 rock = mix(sky.rgb * 0.42 + hueA.rgb * 0.030, mix(sky.rgb, hueA.rgb, 0.32) * 0.78, light), snow = mix(mix(sky.rgb, vec3(0.80, 0.86, 1.0), 0.62) * 0.62, vec3(0.97), light) * (0.74 + 0.40 * ridge) * mix(1.0, 0.66, smoothstep(-0.03, 0.05, f + 0.05 * (ridge - 0.5)));
            vec3 hill = mix(rock * (0.8 + 0.4 * ridge), snow, smoothstep(-0.004, 0.012, e - line_));
            air = mix(air, mix(hill, heaven(vec3(d.x, 0.04, d.z)), exp(-e * 17.0) * 0.8), smoothstep(-soft, soft, m - e));
        }
        col = mix(air, t.rgb, t.a);
    }
    // The glow of the town in the haze.
    col += mix(gas(pick(1.0)), gas(pick(0.0)), 0.5 + 0.5 * sin(a * 2.0)) * exp(-e * 16.0) * mix(0.12, 0.02, light) * (1.0 + 0.9 * bass);
    if (d.y < soft) col = mix(streets(vec3(d.x, min(d.y, -1e-3), d.z), fine_), col, smoothstep(-soft, soft, d.y));
    FRAGCOLOR = vec4(col, 1.0);
}
