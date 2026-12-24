VARYING vec3 way;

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
// Height and slope of a smooth noise.
vec3 swell(vec2 p)
{
    vec2 i = floor(p), f = fract(p), u = f * f * (3.0 - 2.0 * f), du = 6.0 * f * (1.0 - f);
    vec4 h = corners(i);
    float a = h.x, b = h.y, c = h.z, d = h.w;
    return vec3(a + (b - a) * u.x + (c - a) * u.y + (a - b - c + d) * u.x * u.y, du * (vec2(b - a, c - a) + (a - b - c + d) * u.yx));
}
// The city along the shore: three rows of towers all the way around, as tall as
// the music makes them. a is a turn around the horizon, e the height over it.
vec4 city(float a, float e, float soft)
{
    vec3 col = vec3(0.0);
    float cover = 0.0, part = fract(a / 6.2831853);
    float district = 0.30 + 0.70 * pow(0.5 + 0.5 * sin(part * 6.2831853 * 3.0 + 0.6), 2.0);
    vec3 haze = heaven(vec3(cos(a), 0.03, sin(a)));
    for (int i = 0; i < 3; ++i) {
        float t = float(i) * 0.5, many = i == 0 ? 420.0 : i == 1 ? 300.0 : 210.0, u = part * many, id = floor(u), x = abs(fract(u) - 0.5);
        float h1 = hash2(vec2(id, 11.0 + float(i))), h2 = fract(h1 * 57.3), h3 = fract(h1 * 211.7);
        float tall = (0.010 + 0.085 * h1 * h1 * h1 * (1.25 - 0.40 * t)) * district + 0.004;
        tall += heard(mod(id, 16.0) / 15.0) * 0.030 * district * (0.4 + 0.6 * h2);
        float wide = 0.32 + 0.17 * h2, px = soft * many * 0.16;
        // Some step in near the top.
        if (h3 > 0.55 && e > tall * 0.72) wide *= 0.62;
        float in_ = smoothstep(px, -px, x - wide) * smoothstep(soft, -soft, e - tall);
        if (in_ <= 0.0) continue;
        vec3 tube = gas(pick(floor(h2 * 4.0))), body_ = mix(sky.rgb * 0.30 + hueA.rgb * 0.012, mix(sky.rgb, hueA.rgb, 0.30) * 0.62, light);
        vec2 g = vec2((fract(u) - 0.5) * 11.0, e * many * 1.75), w = abs(fract(g) - 0.5);
        float lamp = step(hash2(floor(g) + vec2(id * 13.0, float(i) * 7.0)), 0.30) * step(max(w.x, w.y), 0.30) * smoothstep(1.1, 0.5, soft * many * 1.75);
        vec3 c = body_ + mix(mix(hueD.rgb, vec3(1.0, 0.85, 0.6), 0.5), tube, 0.45) * lamp * mix(0.62, 0.10, light);
        // A tube along the edges of some, and one that climbs with the music.
        float line_ = max(smoothstep(px * 1.4 + 0.02, 0.0, abs(x - wide)), smoothstep(soft * 1.6 + 0.0004, 0.0, abs(e - tall)));
        c += tube * line_ * step(0.40, h3) * mix(1.25, 0.55, light) * (0.6 + 0.8 * bass);
        c += tube * step(x, 0.05) * step(h3, 0.25) * step(e, tall * (0.25 + 0.75 * heard(h2))) * mix(1.1, 0.5, light);
        c = mix(c, haze, (1.0 - t) * mix(0.45, 0.62, light));
        col = mix(col, c, in_); cover = max(cover, in_);
    }
    return vec4(col, cover);
}
vec3 water(vec3 d, vec3 eye, float fine_)
{
    // Where the look meets the sea, far below the road.
    float far = (eye.y + 26.0 + rise.x) / max(-d.y, 1e-4);
    vec2 slope = vec2(0.0);
    // A pixel out there is long and thin: waves smaller than it are not drawn.
    // Waves stand up, so seen from low down they are taller than a flat picture of
    // them: the way out is drawn together.
    float out_ = 16.7 * pow(far, 0.3), print = far * fine_ / max(-d.y, 0.004) * 5.01 * pow(far, -0.7) * 0.55, rough = 0.0, high = 0.0;
    // It lies still for a moment where the way begins again.
    float f = 0.16, tall = (0.95 + 0.9 * wind + 0.6 * bass) * smoothstep(0.0, 500.0, min(gone.x, 60000.0 - gone.x)), all = 0.0;
    mat2 turn = mat2(0.80, 0.60, -0.60, 0.80), back = mat2(1.0);
    // Sideways a wave keeps its true width.
    vec2 ahead = normalize(d.xz), q0 = gone + ahead * out_, q = q0;
    for (int i = 0; i < 6; ++i) {
        float seen = smoothstep(0.9, 0.25, print * f);
        vec3 w = swell(q * f * vec2(1.0, 0.62) + vec2(time * (0.42 + 0.16 * float(i)), time * 0.11 * float(i)));
        // Folded, so that crests are sharp and troughs are round.
        float s = 2.0 * w.x - 1.0, sharp = 1.0 - abs(s);
        if (seen > 0.0) slope += back * (-sign(s) * 2.0 * w.yz * vec2(1.0, 0.62) * f * tall) * seen;
        rough += tall * f * (1.0 - seen);
        high += sharp * sharp * tall; all += tall;
        q = q * turn;
        back = turn * back;
        tall *= 0.50; f *= 1.93;
    }
    high /= all;
    vec3 n = normalize(vec3(-slope.x, 1.0, -slope.y));
    float face = max(dot(n, -d), 0.0), mirror = 0.03 + 0.80 * pow(1.0 - face, 4.0) / (1.0 + rough * 1.6);
    vec3 r = reflect(d, n);
    r.y = abs(r.y) + 0.05 + 0.20 * min(rough, 1.0);
    r = normalize(r);
    vec3 sea = mix(mix(hueC.rgb, hueE.rgb, 0.35), vec3(0.08, 0.22, 0.22), mix(0.45, 0.72, light)), deep = mix(sky.rgb * 0.45 + sea * 0.055, sea * 0.30, light);
    vec3 c = deep + sea * mix(0.10, 0.42, light) * smoothstep(0.32, 0.72, high);
    vec3 above = heaven(r);
    c = mix(c, mix(above, vec3(dot(above, vec3(0.30, 0.59, 0.11))) * mix(vec3(1.0), vec3(0.92, 1.02, 1.0), light), 0.55 * light), clamp(mirror, 0.0, 1.0));
    c += sunshine() * pow(max(dot(r, sun), 0.0), 60.0) * 0.8;
    // Foam where the crests break.
    float fine = smoothstep(0.8, 0.15, print * 3.0);
    if (fine > 0.0) {
        float froth = noise(q0 * 2.3 + time * 0.2) * 0.55 + 0.45 * noise(q0 * vec2(7.0, 5.0) - time * 0.3);
        float foam = smoothstep(0.70, 0.84, high + (froth - 0.62) * 0.75 * fine + 0.05 * wind) * fine;
        c = mix(c, mix(low() * 0.75 + ink.rgb * 0.10, vec3(0.95, 0.98, 0.98), light), foam * mix(0.40, 0.62, light));
    }
    // The city, drawn down over the waves.
    vec4 town = city(atan(d.z, d.x) + slope.y * 0.012, max(0.0, -d.y * 0.62 + slope.x * 0.010 + (high - 0.4) * 0.012), 0.004);
    c += town.rgb * town.a * mix(1.15, 0.25, light) * exp(d.y * 9.0);
    return mix(c, mix(heaven(vec3(d.x, 0.02, d.z)), sea * mix(0.25, 0.7, light), 0.38), smoothstep(500.0, 9000.0, far));
}
// Dry hills behind it, with the light of a tube along each ridge.
vec4 land(float a, float e, float soft)
{
    vec3 col = vec3(0.0);
    float cover = 0.0;
    for (int i = 0; i < 3; ++i) {
        float k = float(i), w = a + 1.7 * k;
        float crest = (0.105 - 0.030 * k) * (0.55 + 0.25 * sin(w * 2.0 + k) + 0.20 * sin(w * 5.0 + 2.0 * k)) + 0.010 * sin(w * 13.0 + k) + 0.005 * sin(w * 29.0) + 0.0022 * sin(w * 71.0 + 3.0 * k);
        float on = smoothstep(soft, -soft, e - crest);
        if (on <= 0.0 && e > crest + 0.03) continue;
        vec3 tube = gas(pick(k + 1.0)), c = mix(sky.rgb * (0.34 - 0.05 * k) + tube * 0.010, mix(sky.rgb, mix(hueD.rgb, hueA.rgb, 0.4), 0.30) * (0.86 - 0.10 * k), light);
        // Lines of equal height, brighter where the hill is near its top.
        float below = crest - e, ring = abs(fract(below * 62.0 / (1.0 + below * 9.0)) - 0.5) * 2.0, thin = soft * 62.0 * 2.2;
        c += tube * smoothstep(1.0 - thin * 1.6, 1.0, ring) * exp(-below * 30.0) * mix(0.34, 0.22, light) * smoothstep(0.75, 0.25, thin);
        col = mix(col, c, on); cover = max(cover, on);
        col += tube * exp(-abs(below) / (soft * 1.2 + 0.0006)) * mix(0.55, 0.30, light) * (0.45 + 0.9 * mid);
        cover = max(cover, exp(-abs(below) / (soft * 1.2 + 0.0006)));
    }
    return vec4(col, cover);
}
// Curtains of light over all of it, that the high notes shake.
vec3 curtains(vec3 d)
{
    float a = atan(d.z, d.x), fold = a / 6.2831853, e = d.y;
    vec3 sum = vec3(0.0);
    for (int i = 0; i < 2; ++i) {
        float k = float(i), foot = 0.17 + 0.10 * k + 0.055 * sin(a * (2.0 + k) + time * 0.07 + 2.0 * k) + 0.022 * sin(a * (7.0 + 2.0 * k) - time * 0.19);
        float up = e - foot;
        if (up <= -0.012) continue;
        float folds = 0.45 + 0.55 * lapnoise(vec2(fold * (164.0 + 56.0 * k) + time * 0.5 + sin(a * 9.0) * 2.0, 3.5 + k), 164.0 + 56.0 * k), reach = 0.10 + 0.16 * lapnoise(vec2(fold * 31.0 + 40.0 * k, time * 0.10), 31.0);
        float veil = smoothstep(-0.012, 0.012, up) * exp(-max(up, 0.0) / reach);
        sum += mix(gas(pick(2.0 + k)), gas(pick(1.0 + 2.0 * k)), clamp(up / 0.3, 0.0, 1.0)) * veil * folds * (0.6 + 0.4 * sin(a * 3.0 + k * 2.0 + time * 0.05));
    }
    return sum * (0.16 + 0.42 * treble + 0.14 * nitro);
}
void MAIN()
{
    // The road turns and climbs, so the world turns around it.
    vec3 d = normalize(way), col;
    float soft = fwidth(d.y) + 1e-5, turned_ = atan(here.z), c = cos(turned_), s = sin(turned_);
    d = normalize(vec3(d.x * c - d.z * s, d.y + rise.y * d.x, d.z * c + d.x * s));
    float a = atan(d.z, d.x), fine_ = fwidth(d.y);
    if (d.y > -soft) {
        // What stands in front first: there is no sky to work out behind a tower.
        vec4 t = d.y < 0.16 ? city(a, d.y, soft) : vec4(0.0), l = d.y < 0.19 && t.a < 0.999 ? land(a, d.y, soft) : vec4(0.0);
        l.a = min(l.a, 1.0);
        col = vec3(0.0);
        if (t.a + l.a * (1.0 - t.a) < 0.999) {
        vec2 cover = clouds(d);
        col = clouded(d, cover);
        vec2 g = vec2(a * 60.0, d.y * 70.0), i = floor(g);
        float h = hash2(i), star = step(0.955, h) * smoothstep(0.10, 0.0, length(fract(g) - 0.5 - 0.6 * (vec2(fract(h * 91.0), fract(h * 57.0)) - 0.5)));
        if (star > 0.0 && light < 0.99) col += ink.rgb * star * (0.6 + 0.4 * sin(time * (1.0 + h) + h * 90.0)) * smoothstep(0.12, 0.4, d.y) * (1.0 - light) * (1.0 - 0.8 * cover.x);
        vec3 veils = curtains(d);
        col = mix(col + veils, col * (0.775 + 0.5 * veils), light);
        }
        col = mix(mix(col, l.rgb, l.a), t.rgb, t.a);
        // The glow of the city in the haze.
        col += mix(gas(pick(1.0)), gas(pick(0.0)), 0.5 + 0.5 * sin(a * 2.0)) * exp(-max(d.y, 0.0) * 26.0) * mix(0.075, 0.02, light) * (1.0 + 1.2 * bass);
    }
    if (d.y < soft) col = mix(water(vec3(d.x, min(d.y, -1e-4), d.z), CAMERA_POSITION, fine_), d.y > -soft ? col : vec3(0.0), smoothstep(-soft, soft, d.y));
    FRAGCOLOR = vec4(col, 1.0);
}
