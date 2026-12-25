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
// The six colors of the theme in a circle, as the bow has them: t goes around it once.
// The scene works them out, as they are the same for every pixel.
vec3 bow(float t)
{
    float x = fract(t) * 6.0, f = fract(x);
    int i = min(int(x), 5);
    f = f * f * (3.0 - 2.0 * f);
    return i < 3 ? mix(bowA[i].rgb, bowA[i + 1].rgb, f) : mix(bowB[i - 3].rgb, bowB[i - 2].rgb, f);
}
// The color of the bridge at a place: it drifts along it and is another one from each side.
float shimmer(float along, float side) { return along * 0.00390625 + 0.045 * side + 0.10 * sin(along * 6.2831853 / 96.0 + time * 0.7) + time * 0.03; }
// The marks stand every 96 m: between them it belongs to the ships.
float stands(float k) { return step(mod(k, 6.0), 0.5); }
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
    // Most of it comes from the bridge itself.
    vec3 side = bow(shimmer(here.x + p.x, p.z)) * (0.12 + 0.20 * abs(n.z) + 0.40 * max(-n.y, 0.0)) * (0.8 + 0.8 * bass + 1.2 * wave(p.x));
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
// How far p is above the outline of a gable with its foot at (0, y).
float gable(vec2 p, float y, float wide, float tall) { return max((p.y - y) / tall + abs(p.x) / wide - 1.0, (y - p.y) / tall); }
// Halls and stave churches along the shore, in two rows, with fire in their windows. The
// music lights beacons on some. a is a turn around the horizon, e the height over it.
vec4 city(float a, float e, float soft)
{
    vec3 col = vec3(0.0);
    float cover = 0.0, part = fract(a / 6.2831853), district = smoothstep(0.35, 0.75, 0.5 + 0.5 * sin(part * 6.2831853 * 5.0 + 0.6));
    vec3 haze = heaven(vec3(cos(a), 0.03, sin(a)));
    for (int i = 0; i < 2; ++i) {
        float many = i == 0 ? 168.0 : 112.0, u = part * many, id = floor(u), x = fract(u) - 0.5, h1 = hash2(vec2(id, 11.0 + float(i))), h2 = fract(h1 * 57.3), h3 = fract(h1 * 211.7);
        if (h3 > 0.35 + 0.65 * district) continue;
        // In units of the house: as wide as one place, y to the same scale.
        float unit_ = 6.2831853 / many;
        vec2 p = vec2(x, e / unit_);
        float px = soft / unit_ + 0.004, tall = 0.45 + 0.30 * h1, d;
        if (h2 > 0.62) {
            // A stave church: roof over roof, each smaller.
            d = min(gable(p, 0.10, 0.40, 0.42), max(abs(p.x) - 0.30, p.y - 0.16));
            d = min(d, min(gable(p, 0.40, 0.27, 0.40), max(abs(p.x) - 0.17, p.y - 0.46)));
            d = min(d, min(gable(p, 0.72, 0.16, 0.62), max(abs(p.x) - 0.09, p.y - 0.76)));
            tall = 1.34;
        } else {
            // A long hall with a bent ridge.
            float ridge = tall * (0.80 + 0.55 * x * x);
            d = max(p.y - ridge + 1.6 * max(abs(p.x) - 0.34, 0.0) , abs(p.x) - 0.47);
        }
        // Crossed boards where the gable ends.
        vec2 q = vec2(abs(p.x), p.y - tall * (h2 > 0.62 ? 1.0 : 0.80));
        d = min(d, max(abs(q.x - q.y * 0.55) - 0.010, max(-q.y - 0.05, q.y - 0.11)));
        float in_ = smoothstep(px, -px, d);
        vec3 fire = mix(mix(hueD.rgb, hueF.rgb, 0.35), vec3(1.0, 0.62, 0.25), 0.5);
        // A beacon beside it, as high as its note.
        float loud = heard(mod(id, 16.0) / 15.0), beam = h3 < 0.22 ? exp(-abs(x - 0.42) * 26.0 / (1.0 + p.y)) * exp(-p.y / (0.15 + 1.6 * loud)) : 0.0;
        col += fire * beam * mix(0.9, 0.35, light) * (1.0 - cover);
        if (in_ > 0.0) {
            vec3 c = mix(sky.rgb * 0.24 + hueA.rgb * 0.010, mix(sky.rgb, hueA.rgb, 0.25) * 0.50, light);
            // Snow on the roofs, seen as a pale rim, and lit windows below.
            c += mix(sky.rgb, ink.rgb, 0.6) * smoothstep(-0.055, -0.01, d) * mix(0.20, 0.45, light);
            vec2 g = vec2(p.x * 9.0, p.y * 9.0), w = abs(fract(g) - 0.5);
            c += fire * step(p.y, 0.24) * step(abs(p.x), 0.30) * step(hash2(floor(g) + vec2(id * 13.0, float(i))), 0.45) * step(max(w.x * 1.4, w.y), 0.34) * smoothstep(0.30, 0.10, px * 2.0) * mix(1.3, 0.4, light) * (0.8 + 0.5 * bass);
            c = mix(c, haze, (i == 0 ? 0.42 : 0.12) * mix(1.0, 1.3, light));
            col = mix(col, c, in_); cover = max(cover, in_);
        }
        cover = max(cover, min(beam * 0.8, 1.0) * light);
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
// The walls of the fjord: steep, with snow down to where it is too steep to hold it.
float crest(float part, float k)
{
    float w = part * 6.2831853, r = 1.0 - abs(2.0 * lapnoise(vec2(part * 23.0 + 7.0 * k, k), 23.0) - 1.0), s = 1.0 - abs(2.0 * lapnoise(vec2(part * 61.0 + 11.0 * k, k + 4.0), 61.0) - 1.0), t = lapnoise(vec2(part * 240.0, k + 9.0), 240.0) * 0.7 + lapnoise(vec2(part * 700.0, k + 2.0), 700.0) * 0.3;
    return (0.30 - 0.11 * k) * (0.30 + 0.42 * r * r + 0.17 * s * s + 0.09 * t) * (0.72 + 0.28 * sin(w * 3.0 + 2.1 * k)) ;
}
vec4 land(float a, float e, float soft)
{
    vec3 col = vec3(0.0);
    float cover = 0.0, part = fract(a / 6.2831853);
    for (int i = 0; i < 2; ++i) {
        float k = float(i), top = crest(part, k), on = smoothstep(soft, -soft, e - top);
        if (on <= 0.0) continue;
        float below = top - e, tilt = (crest(part + 0.0012, k) - top) / 0.0012 * 0.16;
        // Gullies that run down from the ridge, wandering a little.
        float drift = lapnoise(vec2(part * 90.0, below * 9.0 + k * 3.0), 90.0) * 3.0;
        float gully = lapnoise(vec2(part * 520.0 + drift, below * 17.0 + k * 5.0), 520.0), fine = lapnoise(vec2(part * 2200.0 + drift * 2.0, below * 130.0), 2200.0);
        float snow = smoothstep(0.03, -0.09, below - 0.13 * gully) * smoothstep(0.22, 0.52, gully * 0.65 + fine * 0.45);
        vec3 lights = bow(shimmer(here.x, 0.0) + part * 2.0 + 0.3) ;
        vec3 rock = mix(sky.rgb * (0.26 - 0.06 * k) + hueA.rgb * 0.008, mix(sky.rgb, mix(hueA.rgb, vec3(0.30, 0.34, 0.42), 0.6), 0.55) * (0.84 - 0.12 * k), light) * (0.75 + 0.5 * fine);
        // The moon is on one side of each ridge.
        float lit_ = smoothstep(0.6, -0.6, tilt + 0.9 * (gully - 0.5));
        rock *= 0.65 + 0.6 * lit_;
        vec3 white = mix(mix(sky.rgb, ink.rgb, 0.50) * (0.16 + 0.44 * lit_) + lights * 0.07 * (1.0 + 2.0 * mid), vec3(0.93, 0.95, 0.98), light);
        vec3 c = mix(rock, white, snow);
        c += lights * exp(-abs(below) / (soft * 1.5 + 0.0012)) * mix(0.22, 0.05, light) * (0.5 + 0.9 * mid);
        c = mix(c, heaven(vec3(cos(a), 0.04, sin(a))), mix(0.40, 0.55, light) * (1.0 - 0.75 * k) * exp(-e * 5.0) + 0.25 * exp(-e * 40.0));
        col = mix(col, c, on); cover = max(cover, on);
    }
    return vec4(col, cover);
}
// The northern lights over all of it: folded bands with rays that reach high up.
vec3 curtains(vec3 d)
{
    float a = atan(d.z, d.x), fold = a / 6.2831853, e = d.y;
    vec3 sum = vec3(0.0);
    for (int i = 0; i < 3; ++i) {
        float k = float(i), foot = 0.16 + 0.13 * k + 0.075 * sin(a * (2.0 + k) + time * 0.06 + 2.0 * k) + 0.030 * sin(a * (7.0 + 2.0 * k) - time * 0.17) + 0.010 * sin(a * (19.0 + k) + time * 0.4);
        float up = e - foot;
        if (up <= -0.015) continue;
        float rays = lapnoise(vec2(fold * (220.0 + 60.0 * k) + sin(a * 9.0 + time * 0.1) * 3.0, time * 0.25 + 3.5 * k), 220.0 + 60.0 * k), tall = 0.09 + 0.38 * lapnoise(vec2(fold * 37.0 + time * 0.05, time * 0.08 + 5.0 * k), 37.0);
        float veil = smoothstep(-0.015, 0.012, up) * exp(-max(up, 0.0) / (tall * (0.45 + 0.8 * rays)));
        float t = shimmer(here.x, 0.0) + 0.17 * k + fold * 2.0;
        sum += mix(bow(t + 0.35), bow(t + 0.62), clamp(up / 0.35, 0.0, 1.0)) * veil * (0.35 + 0.85 * rays) * (0.62 + 0.38 * sin(a * 3.0 + k * 2.0 + time * 0.05)) * (0.7 + 0.8 * heard(0.2 + 0.3 * k));
    }
    return sum * (0.95 + 0.40 * treble + 0.14 * nitro);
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
        vec4 t = d.y < 0.11 ? city(a, d.y, soft) : vec4(0.0), l = d.y < 0.31 && t.a < 0.999 ? land(a, d.y, soft) : vec4(0.0);
        l.a = min(l.a, 1.0);
        col = vec3(0.0);
        if (t.a + l.a * (1.0 - t.a) < 0.999) {
        vec2 cover = clouds(d) * vec2(mix(0.40, 1.0, light), 1.0);
        col = clouded(d, cover);
        vec2 g = vec2(a * 60.0, d.y * 70.0), i = floor(g);
        float h = hash2(i), star = step(0.955, h) * smoothstep(0.10, 0.0, length(fract(g) - 0.5 - 0.6 * (vec2(fract(h * 91.0), fract(h * 57.0)) - 0.5)));
        if (star > 0.0 && light < 0.99) col += ink.rgb * star * (0.6 + 0.4 * sin(time * (1.0 + h) + h * 90.0)) * smoothstep(0.12, 0.4, d.y) * (1.0 - light) * (1.0 - 0.8 * cover.x);
        // A clear winter night, so that the lights have it to themselves.
        col *= mix(0.55, 1.0, light);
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
