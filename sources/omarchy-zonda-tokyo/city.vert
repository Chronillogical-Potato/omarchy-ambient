VARYING vec3 world;
VARYING vec3 turned;
VARYING vec3 own;   // meters across the front and up, how high the roof is
VARYING vec3 which; // the face (0 the front, 1 the sides, 2 the roof), its number, its row
VARYING float along; // how far ahead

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
// Puts a piece whose own middle lies x meters ahead: `aside` meters off the middle of the
// road, turned with it. p is along it, up, and away from the road's middle.
vec2 heading(float x) { return normalize(vec2(1.0, middle(x + 1.0).x - middle(x - 1.0).x) * vec2(2.0, 1.0)); }
vec3 put(float x, vec3 p, vec2 t) { vec2 m = middle(x); return vec3(x + p.x * t.x - p.z * t.y, p.y + m.y, m.x + p.x * t.y + p.z * t.x); }
// The town neither rises nor ends: it is lost in the haze, ahead of the car and behind it.
// Pieces closer than HAZY are solid. A second model, that lets the sky through, draws the ones
// beyond it, so that only those few are blended.
const float HAZY = 290.0;
bool mine(float x) { return (abs(x) < HAZY) == (beyond < 0.5); }
float mist(float x) { return smoothstep(384.0, 312.0, abs(x)); }
// 0, 1, -1, 2, -2...: from the car outwards, so that what is near covers what is not.
float outwards(int i) { return float((i & 1) == 1 ? (i + 1) / 2 : -(i / 2)); }
void MAIN()
{
    // A row of houses on both sides, and towers behind it, one for every other house.
    int i = INSTANCE_INDEX;
    bool back = i >= 66;
    float s = (i & 1) == 0 ? 1.0 : -1.0, lot = back ? 48.0 : LOT, k = floor(here.x / lot) + outwards((back ? i - 66 : i) / 2), x = (k + 0.5) * lot - here.x;
    vec2 f = front(back ? k + 700.0 : k, s);
    float n = mod(k, LAP / lot) + side_(s) + (back ? 1500.0 : 1200.0), h = hash(n), deep = back ? 26.0 : 17.0, wide_ = back ? 24.0 + 14.0 * h : 17.0 + 6.0 * h, high = back ? mix(46.0 + 62.0 * hash(n + 0.125), 4.0, open_(k * lot + 1.0)) : f.y, foot = -34.0;
    high += (back ? 1.5 : 0.8) * heard(fract(h * 7.0)) * step(0.5, h);
    vec3 v = VERTEX;
    float z = back ? 46.0 + 10.0 * h : f.x;
    vec2 t = heading(x);
    world = put(x, vec3(v.x * wide_, 0.0, s * (z + v.z * deep)), t);
    world.y += mix(foot, high, v.y);
    vec3 q = vec3(NORMAL.x, NORMAL.y, NORMAL.z * s);
    turned = vec3(q.x * t.x - q.z * t.y, q.y, q.x * t.y + q.z * t.x);
    own = vec3(NORMAL.z != 0.0 ? v.x * wide_ : v.z * deep, mix(foot, high, v.y), high);
    which = vec3(NORMAL.y > 0.5 ? 2.0 : NORMAL.x != 0.0 ? 1.0 : 0.0, n, back ? 1.0 : 0.0);
    along = x + v.x * wide_;
    // A face that looks away is left out here: where the sky shows through it would be seen.
    POSITION = !mine(x) || dot(turned, CAMERA_POSITION - world) < 0.0 ? vec4(2.0, 2.0, 2.0, 1.0) : VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
