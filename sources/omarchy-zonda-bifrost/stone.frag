VARYING vec3 world;
VARYING vec3 turned;
VARYING vec4 own;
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
// One light for all that stands beside the bridge: the moon, the marks, and the bridge from
// below; then the haze.
vec3 seen_(vec3 base, vec3 n, vec3 look, float away, vec3 lamps, vec3 edge, float wet, vec3 glow)
{
    if (dot(n, look) < 0.0) n = -n;
    float graze = pow(1.0 - max(dot(n, look), 0.0), 3.0);
    vec3 r = reflect(-look, n), c = lit(base, n, lamps);
    c += heaven(vec3(r.x, abs(r.y), r.z)) * wet * (0.08 + 0.6 * graze);
    c += edge * graze * mix(0.55, 0.20, light) * (0.6 + 0.5 * bass);
    float strong = max(glow.r, max(glow.g, glow.b));
    c = mix(c + glow, mix(c, glow / max(strong, 1e-3) * 0.8, clamp(strong, 0.0, 0.9)), light);
    return mix(c, heaven(vec3(-look.x, max(-look.y, 0.03), -look.z)), smoothstep(110.0, 258.0, away));
}
// Two threads plaited in a band: x along it, y across from -1 to 1. How raised, 0 to 1.
float plait(vec2 p)
{
    float a = sin(p.x) * 0.55, soft = fwidth(p.x) * 0.5 + fwidth(p.y);
    if (soft > 1.2) return 0.4;
    vec2 d = abs(vec2(p.y - a, p.y + a)) * inversesqrt(1.0 + 0.3 * cos(p.x) * cos(p.x));
    float over = step(0.0, cos(p.x) * sin(p.x)), top = over > 0.5 ? d.x : d.y, low_ = over > 0.5 ? d.y : d.x;
    float t = smoothstep(0.26 + soft, 0.20, top), u = smoothstep(0.26 + soft, 0.20, low_) * smoothstep(0.30, 0.42 + soft, top);
    float border = smoothstep(0.84 - soft, 0.90, abs(p.y));
    return max(max(t, u), border);
}
void MAIN()
{
    vec3 look = CAMERA_POSITION - world, n = normalize(turned), glow = vec3(0.0);
    float away = length(look), x = world.x, id = own.w, wet = 0.15;
    look /= away;
    vec2 q = world.zy + vec2(id * 7.0, 0.0);
    float grit = noise(q * 2.1 + world.x * 0.7) * 0.6 + noise(q * 7.3 + here.x * 0.0) * 0.4;
    vec3 slate = mix(mix(sky.rgb, ink.rgb, 0.22) * 0.34 + 0.012, mix(vec3(0.42, 0.44, 0.48), sky.rgb, 0.35) * 0.85, light), base = slate * (0.55 + 0.75 * grit);
    vec3 aurora = bow(shimmer(here.x + x, 0.0) + 0.35);
    if (own.z > 0.5) {
        // Snow lies where the rock is flat.
        base = mix(base * 0.7, mix(mix(sky.rgb, ink.rgb, 0.65) * 0.55, vec3(0.92, 0.95, 0.98), light), smoothstep(0.35, 0.75, n.y + 0.4 * (grit - 0.5)));
    } else {
        // A serpent that runs around the stone with runes along its back, and the mark inside it.
        vec2 p = vec2((own.x - 0.5) * 0.52, own.y - 0.48);
        vec2 b = abs(p + vec2(0.0, 0.02)) - vec2(0.145, 0.335) + 0.11;
        float d = length(max(b, 0.0)) + min(max(b.x, b.y), 0.0) - 0.11, soft = fwidth(p.y) + fwidth(p.x) + 1e-5;
        float lines = smoothstep(soft + 0.0035, 0.0025, abs(abs(d) - 0.036));
        // How far around it: the straight sides and the ends.
        float a = atan(p.x, p.y), around = (abs(p.y) < 0.24 ? 0.0 : 0.0) + a / 6.2831853;
        float along_ = p.x > 0.0 ? 0.36 - p.y : 1.08 + p.y;
        float cut = abs(d) < 0.026 && abs(p.y) < 0.30 ? texture(runes, vec2(along_ * 0.55 + id * 0.17, 0.5 - (p.x > 0.0 ? -d : -d) / 0.052)).r : 0.0;
        vec2 e = vec2(own.x > 0.5 ? p.x : p.x, p.y - 0.02) / 0.0125;
        // The place of the mark, 15 cells wide, upright on both faces.
        float mark = (0.5 - texture(outline, (e + 12.5) / 25.0).r) * 8.0, inside = max(abs(e.x), abs(e.y)) < 12.0 ? smoothstep(-0.1 - soft * 40.0, 0.1 + soft * 40.0, mark) : 0.0;
        float near = 0.35 + 1.0 * exp(-pow((x - 14.0) / 40.0, 2.0)) + 1.2 * wave(x), level = heard(fract(id * 0.381966));
        base *= 1.0 - 0.6 * max(max(lines, cut), inside);
        glow = (aurora * (lines * 0.8 + cut * (0.9 + 1.4 * level)) + mix(aurora, tint((here.x + x) / GATE), 0.6) * inside * (0.55 + 1.2 * heard(own.y) + 0.5 * kick)) * near;
        // Lichen at its foot.
        base = mix(base, hueE.rgb * mix(0.10, 0.30, light), smoothstep(0.55, 0.75, grit) * smoothstep(0.35, 0.0, own.y) * 0.6);
    }
    FRAGCOLOR = vec4(seen_(base, n, look, away, lamps, aurora, wet, glow), 1.0);
}
