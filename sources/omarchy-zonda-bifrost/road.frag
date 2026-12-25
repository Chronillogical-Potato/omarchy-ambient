VARYING vec3 world;
VARYING vec3 turned;
VARYING vec2 at;
VARYING vec3 lamps;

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
SHARED_VARS { float reach; };
void DIRECTIONAL_LIGHT() { SHARED.reach = SHADOW_CONTRIB; }
void AMBIENT_LIGHT() {}
void SPECULAR_LIGHT() {}

float band(float d, float wide) { float a = fwidth(d) + 1e-4; return 1.0 - smoothstep(wide, wide + a * 1.5, abs(d)); }
// The bridge of the gods: "of three colors, and very strong, and made with more craft and
// cunning than other works". Three strands of the northern light, plaited as the carvers
// of the ships did it, in a floor as clear as ice; runes run along both sides.
void MAIN() { SHARED.reach = 1.0; BASE_COLOR = vec4(1.0); }
void POST_PROCESS()
{
    vec3 look = CAMERA_POSITION - world, n = vec3(0.0, 1.0, 0.0);
    float away = length(look), along = here.x + at.x, side = abs(at.y), x = at.x;
    look /= away;
    float px = fwidth(at.y) + 1e-4, lx = fwidth(along) + 1e-4, face = max(look.y, 0.0), hush = smoothstep(120.0, 40.0, away);
    float near = 0.50 + 0.7 * exp(-x * x / 300.0) + 1.1 * wave(x) + 0.5 * nitro;
    // Clear ice, with the dark under it and a few veins.
    float vein = lapnoise(vec2(along * 0.09375, at.y * 0.8 + 5.0), 576.0);
    vec3 base = mix(mix(sky.rgb * 0.30, sky.rgb * 0.18 + hueA.rgb * 0.05, vein), mix(sky.rgb, vec3(0.36, 0.50, 0.64), 0.70) * (0.24 + 0.14 * vein), light);
    vec3 glow = vec3(0.0);
    float solid_ = 0.0;
    // Light that streams along it, drawn out by the speed: the higher the look, the more colors.
    float film = shimmer(along, at.y) + 0.50 * face + 0.16 * look.z + 0.30 * vein;
    float bent = at.y + 0.5 * sin(along * 6.2831853 / 64.0 + time * 0.4) + vein * 1.2;
    float stream = lapnoise(vec2(along * 0.09375 - time * 2.4, bent * 1.7), 576.0), thread = px < 0.16 ? lapnoise(vec2(along * 0.1875 - time * 5.1, bent * 7.0), 1152.0) : 0.5;
    float flow = smoothstep(0.30, 0.90, stream), beam_ = pow(smoothstep(0.50, 1.0, thread), 2.0) * smoothstep(0.16, 0.05, px);
    glow += (bow(film + 0.25 * stream) * flow * 0.62 + mix(bow(film + 0.12), vec3(1.0), 0.35) * beam_ * (0.35 + 0.65 * flow) * 0.85) * (0.55 + 0.75 * mid + 0.4 * wave(x) + 0.55 * nitro) * near;
    // The three strands. Each passes over one and under the next.
    vec3 off, high;
    const float TURN = 6.2831853 / 24.0;
    for (int i = 0; i < 3; ++i) {
        float a = along * TURN + float(i) * 2.0943951, slope = 3.25 * TURN * cos(a);
        off[i] = (at.y - 3.25 * sin(a)) / sqrt(1.0 + slope * slope);
        high[i] = sin(2.0 * a);
    }
    float soft = max(px, lx * 0.6), wide = 0.66;
    for (int i = 0; i < 3; ++i) {
        int j = i == 2 ? 0 : i + 1, k = i == 0 ? 2 : i - 1;
        float t = float(i) / 3.0, d = off[i], loud = heard(0.08 + 0.36 * float(i));
        // Dark on both sides of the one that lies over it.
        float under = 1.0;
        if (high[j] > high[i]) under *= smoothstep(wide + 0.10, wide + 0.24 + soft, abs(off[j]));
        if (high[k] > high[i]) under *= smoothstep(wide + 0.10, wide + 0.24 + soft, abs(off[k]));
        vec3 hue = bow(t + film * 0.55);
        // A ribbon with a border and a line cut down its middle, and beads of light that run along it.
        float q = abs(d), on = smoothstep(wide + soft, wide - soft, q) * under;
        float rim = smoothstep(0.05 + soft, 0.015, abs(q - wide + 0.06)) + 0.45 * exp(-abs(q - wide + 0.06) * 9.0), cut_ = smoothstep(0.02, 0.10 + soft, q);
        // Inside it is a curtain, too: rays from one border to the other.
        float weft = lx < 0.5 && on > 0.0 ? mix(0.5, lapnoise(vec2(along * 1.875 + d * 1.5 + t * 90.0, time * 0.8 + t * 5.0), 11520.0), smoothstep(0.5, 0.15, lx)) : 0.5;
        float run = fract(along / 48.0 - time * (0.55 + 0.12 * float(i)) + t), pulse = pow(run, 6.0) * smoothstep(1.0, 0.93, run);
        glow *= 1.0 - 0.45 * on;
        glow += mix(hue, bow(t + film * 0.55 + 0.16), 0.5 + 0.5 * d / wide) * on * (0.55 * rim + (0.10 + 0.55 * weft * weft + 0.55 * loud * weft) * (0.35 + 0.65 * cut_) + 1.1 * pulse * (0.4 + loud)) * near;
        solid_ = max(solid_, on);
        // The light it throws to one side in rays, as a curtain seen from under it.
        float way = i == 1 ? -1.0 : 1.0, s = d * way - wide * 0.8, ray = s < -0.05 || under <= 0.0 ? 0.0 : lapnoise(vec2(along * 0.9375 + t * 40.0 + at.y * 0.35, time * 0.6 + t * 9.0), 5760.0);
        float veil = smoothstep(-0.05, 0.25, s) * exp(-max(s, 0.0) / (0.50 + 2.9 * mix(0.40, ray * ray, hush)));
        glow += bow(t + film * 0.55 + 0.05 + 0.05 * s) * veil * under * (0.42 + 0.75 * loud) * (0.30 + 1.0 * ray) * near;
    }
    // Runes between two lines on each side: they burn as the car comes by and with the notes.
    float z = side - 5.62, line_ = band(abs(z) - 0.50, 0.030);
    float cell = floor(along * 35.0 / 32.0), seen = smoothstep(0.34, 0.10, max(px, lx * 0.5));
    vec2 uv = vec2(along / 32.0, 0.5 - z / 0.80);
    if (at.y < 0.0) uv.x = -uv.x;
    float cut = abs(z) < 0.40 ? mix(0.22, texture(runes, uv).r, seen) : 0.0;
    float call = 0.35 + 0.9 * exp(-pow((x - 4.0) / 14.0, 2.0)) + 1.6 * wave(x) + 1.1 * heard(fract(cell * 0.381966)) ;
    vec3 fire = mix(gas(mix(hueD.rgb, hueF.rgb, 0.35)), bow(film + 0.5), 0.35);
    glow *= 1.0 - 0.80 * step(abs(z), 0.50);
    glow += fire * (cut * call * 1.15 + line_ * 0.55 * near) * mix(1.0, 0.9, light);
    solid_ = max(solid_, max(cut, line_));
    // The edge it ends in.
    float brink = side - 6.55;
    glow += bow(film + 0.12) * (band(brink, 0.05) * 1.5 + exp(-abs(brink) * 4.5) * 0.35) * near;
    // The dark under the car, and its own light on the bridge around it.
    vec2 c = world.xz;
    float under_ = length(max(abs(c - vec2(0.05, 0.0)) - vec2(1.85, 0.72), 0.0)), dark = 1.0 - smoothstep(0.0, 0.42, under_), ao = 1.0 - 0.88 * dark;
    float reach = SHARED.reach;
    vec3 col = base * (sunshine() * sun.y * reach + shade(n) + lamps * 0.8) * ao;
    // It shines out of the floor, so the shadow of the car only dims it.
    glow *= (1.0 - 0.62 * dark) * mix(0.80, 1.0, reach);
    vec3 halo = gas(hueA.rgb) * exp(-under_ * under_ * 3.2) * (0.22 + 0.8 * bass + 0.7 * nitro) * mix(0.55, 0.30, light);
    glow += halo * (0.5 + 0.5 * vein);
    vec2 q2 = vec2(c.x - 2.1, abs(c.y) - 0.70);
    float beam = q2.x > 0.0 ? exp(-q2.y * q2.y / ((0.25 + q2.x * 0.22) * (0.25 + q2.x * 0.22))) * smoothstep(0.0, 0.9, q2.x) / (1.0 + q2.x * q2.x * 0.020) : 0.0;
    glow += (base * 2.0 + 0.02) * vec3(1.0, 0.96, 0.90) * beam * mix(1.0, 0.10, light) * (1.0 + 0.6 * nitro);
    vec2 r2 = vec2((c.x + 2.9) * 0.55, c.y * 0.8);
    glow += (base * 2.0 + 0.015) * vec3(1.0, 0.05, 0.03) * exp(-dot(r2, r2)) * smoothstep(-1.5, -2.6, c.x) * (0.8 + 3.5 * rise.w) * mix(1.0, 0.4, light);
    // By day light does not show on a pale floor: it stains it.
    float strong = max(glow.r, max(glow.g, glow.b));
    vec3 stain = mix(col, glow / max(strong, 1e-3) * (0.50 + 0.30 * min(strong, 1.4)), clamp(strong * 1.1, 0.0, 0.90));
    col = mix(col + glow, stain, light);
    // Ice mirrors more the flatter one looks at it, and least where the strands are.
    float mirror = mix(0.22, 0.88, pow(1.0 - face, 3.0)) * (1.0 - 0.45 * solid_) * mix(1.0, 0.7, light);
    col = mix(col, heaven(vec3(-look.x, 0.03, -look.z)), smoothstep(110.0, 255.0, away));
    COLOR_SUM = vec4(col, 1.0 - mirror * 0.66 * smoothstep(255.0, 60.0, away));
}
