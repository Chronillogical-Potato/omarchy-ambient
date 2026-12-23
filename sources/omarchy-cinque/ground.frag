VARYING vec3 world;
VARYING vec3 turned;
VARYING vec2 spot;
VARYING vec2 kind;
VARYING vec3 own;

// Whole numbers all the way: with sines two neighbours may not agree on a corner.
uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash(float n) { return float(scramble(uint(int(floor(n * 256.0 + 0.5))) + 0x9e3779b9u) >> 8) / 16777216.0; }
float hash2(vec2 p) { ivec2 i = ivec2(floor(p * 64.0 + 0.5)); return float(scramble(uint(i.x) + scramble(uint(i.y) + 0x3c6ef372u)) >> 8) / 16777216.0; }
float noise(vec2 p)
{
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash2(i), hash2(i + vec2(1, 0)), f.x), mix(hash2(i + vec2(0, 1)), hash2(i + vec2(1, 1)), f.x), f.y);
}

// Grass seen from too far for blades.
vec3 turf(vec2 p)
{
    float mown = noise(p * 0.7) * 0.5 + noise(p * 5.0) * 0.3 + noise(p * 31.0) * 0.4;
    return mix(mix(hueE.rgb, vec3(0.25, 0.45, 0.12), 0.5), hueD.rgb, 0.10 + 0.22 * noise(p * 0.23)) * (0.22 + 0.24 * mown);
}

// The hour: a bright afternoon on light themes, the last of dusk on dark ones.
vec3 heaven(vec3 d)
{
    float up = clamp(d.y, 0.0, 1.0), near = pow(max(dot(normalize(vec3(d.x, 0.0, d.z)), normalize(vec3(sun.x, 0.0, sun.z))), 0.0), 2.0);
    vec3 rose = mix(hueB.rgb, hueD.rgb, 0.42);
    vec3 dusk = mix(sky.rgb * 0.75 + hueA.rgb * 0.16, sky.rgb * 0.75 + hueA.rgb * 0.05, sqrt(up));
    dusk = mix(dusk, rose * 0.72, exp(-up * 4.2) * (0.42 + 0.38 * near));
    vec3 day = mix(mix(sky.rgb, vec3(1.0, 0.95, 0.87), 0.55), mix(sky.rgb, mix(hueC.rgb, hueA.rgb, 0.4), 0.46), sqrt(up));
    return mix(dusk, day, light);
}
// The woods along the shore, seen from up here.
vec3 shore() { return mix(mix(sky.rgb * 0.55, mix(hueE.rgb, vec3(0.10, 0.22, 0.14), 0.6), 0.20) * 0.80, mix(mix(hueE.rgb, vec3(0.20, 0.36, 0.16), 0.55), hueA.rgb, 0.18) * 0.52, light); }
vec3 sunshine() { return mix(mix(mix(hueB.rgb, hueD.rgb, 0.55), vec3(1.0), 0.35) * 0.62, vec3(1.42, 1.22, 0.96), light); }
vec3 shade(vec3 n)
{
    vec3 night = mix(sky.rgb * 0.9 + hueA.rgb * 0.20 + ink.rgb * 0.10, sky.rgb * 0.5 + mix(hueB.rgb, hueD.rgb, 0.5) * 0.12, 0.5 - 0.5 * n.y);
    vec3 day = mix(vec3(0.42, 0.47, 0.57), vec3(0.37, 0.32, 0.27), 0.5 - 0.5 * n.y);
    return mix(night, day, light);
}
// The two lanterns and the gate they hang by.
vec3 flame() { return mix(hueD.rgb, vec3(1.0, 0.86, 0.62), 0.45); }
vec3 lanterns(vec3 p, vec3 n)
{
    vec3 sum = vec3(0.0);
    vec3 at[3] = vec3[3](vec3(-2.75, 2.0, -7.9), vec3(1.35, 2.0, -7.9), vec3(-0.7, 1.3, -7.6));
    for (int i = 0; i < 3; ++i) {
        vec3 way = at[i] - p;
        float d2 = dot(way, way);
        sum += flame() * (0.35 + 0.65 * max(dot(n, way / sqrt(d2 + 0.01)), 0.0)) * (i == 2 ? 1.5 : 1.0) / (0.5 + d2 * 0.62);
    }
    return sum * mix(1.35 + 0.8 * bass, 0.10, light);
}
vec3 lit(vec3 albedo, vec3 p, vec3 n, float reach) { return albedo * (sunshine() * max(dot(n, sun), 0.0) * reach + shade(n) + lanterns(p, n)); }

SHARED_VARS { float reach; };
void DIRECTIONAL_LIGHT() { SHARED.reach = SHADOW_CONTRIB; }
void AMBIENT_LIGHT() {}
void SPECULAR_LIGHT() {}

// Petals that have been lying here: how thick they lie at a place.
float strewn(vec2 p)
{
    float s = 0.0;
    vec3 at[4] = vec3[4](vec3(5.5, -3.8, 3.4), vec3(-5.3, -4.8, 3.0), vec3(-5.6, 0.6, 3.2), vec3(6.6, 5.0, 3.0));
    for (int i = 0; i < 4; ++i) { vec2 d = (p - at[i].xy) / at[i].z; s += exp(-dot(d, d) * 1.1); }
    return 0.10 + s * 0.52;
}
vec3 litter(vec3 base, vec2 p, float grain, float n)
{
    vec2 c = p / grain, i = floor(c);
    bool outer = p.x < -12.8 || p.x > 13.8 || p.y < -11.5 || p.y > 11.8;
    for (int k = 0; k < 4; ++k) {
        vec2 o = i + vec2(k & 1, k >> 1) - step(fract(c), vec2(0.5));
        float h = hash2(o + n);
        if (h > 0.66 || (outer && h > 0.115)) continue;
        if (h > strewn(o * grain)) continue;
        vec2 d = c - o - 0.5 - 0.42 * (vec2(hash2(o + n + 3.1), hash2(o + n + 7.7)) - 0.5);
        float a = h * 97.0, s = sin(a), t = cos(a);
        d = vec2(t * d.x - s * d.y, s * d.x + t * d.y);
        float e = length(d / vec2(0.19, 0.30)) - 1.0, f = fwidth(e) + 1e-4;
        if (e < f) {
            vec3 pink = mix(mix(hueB.rgb, hueF.rgb, 0.45), mix(ink.rgb, vec3(1.0), 0.6), 0.35 + 0.45 * fract(h * 53.0));
            base = mix(base, pink * 0.92, (1.0 - smoothstep(-f, f, e)));
        }
    }
    return base;
}
void MAIN() { SHARED.reach = 1.0; BASE_COLOR = vec4(1.0); }
void POST_PROCESS()
{
    vec2 p = world.xz;
    vec3 toEye = CAMERA_POSITION - world;
    float away = length(toEye);
    float shoreMix = smoothstep(24.0, 52.0, away);

    // Setts laid in fans (keep fwidth outside non-uniform branches).
    const float FAN = 1.05;
    vec2 g = p / vec2(FAN, FAN * 0.5);
    float row = floor(g.y), best = 9.0;
    vec2 hub = vec2(0.0);
    for (int i = 1; i >= -1; --i) {
        float r = row + float(i);
        vec2 h = vec2((floor(g.x - 0.5 * mod(r, 2.0)) + 0.5 + 0.5 * mod(r, 2.0)) * FAN, r * FAN * 0.5);
        if (length(p - h) < FAN * 0.5 + 0.02 && p.y >= h.y - 0.001) { hub = h; best = length(p - h); break; }
    }
    if (best > 8.0) { hub = vec2((floor(g.x - 0.5 * mod(row, 2.0)) + 0.5 + 0.5 * mod(row, 2.0)) * FAN, row * FAN * 0.5); best = length(p - hub); }
    float aaX = fwidth(best / 0.088) + 0.02;

    if (shoreMix >= 1.0) {
        COLOR_SUM = vec4(shore(), 1.0);
        return;
    }

    vec3 look = toEye / max(away, 1e-5), n = vec3(0.0, 1.0, 0.0);
    float court = max(max(p.x - 14.5, -16.0 - p.x), p.y - 19.0), lawn = length(p - vec2(-21.5, 16.1)) - 23.72;
    float rough = (p.x > 13.95 && abs(p.y - 6.0) < 1.88) ? 0.25 * (noise(p * 2.0) - 0.5) : 0.0;
    float drive = max(abs(p.y - 6.0) - 1.7 + rough, 14.0 - p.x);
    float wild = smoothstep(-0.05, 0.05, max(min(court, drive), -lawn));

    vec3 base = vec3(0.0);
    float gap = 1.0;
    if (wild < 1.0) {
        vec2 d = p - hub;
        float ring = floor(best / 0.088), around_ = atan(d.x, d.y), many = max(2.0, floor(3.14159 * (ring + 0.5) * 0.088 / 0.105));
        float turn = around_ / 3.14159 * many + ring * 0.37, one = hash2(vec2(ring + hub.x * 7.0, floor(turn) + hub.y * 13.0));
        vec2 f = vec2(abs(fract(best / 0.088) - 0.5), abs(fract(turn) - 0.5));
        gap = max(smoothstep(0.42 - aaX, 0.44 + aaX, f.x), smoothstep(0.42 - aaX, 0.45 + aaX, f.y)) * smoothstep(1.4, 0.4, aaX);
        vec3 stone = mix(mix(ink.rgb, hueD.rgb, 0.22), vec3(0.80, 0.69, 0.58), 0.55);
        float worn = noise(p * 0.55) * 0.6 + noise(p * 2.1) * 0.4;
        base = stone * (0.50 + 0.20 * one * smoothstep(16.0, 4.0, away) + 0.24 * worn);
        base = mix(base, base * 0.42, gap);
        vec2 tilt = ((fract(best / 0.088) - 0.5) * normalize(d + 1e-4)) * 0.42 * smoothstep(12.0, 3.0, away);
        n = normalize(vec3(tilt.x + (one - 0.5) * 0.10, 1.0, tilt.y + (fract(one * 7.0) - 0.5) * 0.10));
    }
    if (wild > 0.0) {
        base = mix(base, turf(p), wild);
        n = normalize(mix(n, vec3(0.0, 1.0, 0.0), wild));
        gap = max(gap, wild);
    }
    base = litter(litter(base, p, 0.085, 0.0), p + 0.31, 0.066, 40.0);
    // The dark under the car, softer the higher the sill.
    vec2 c = vec2(dot(p - car.xy, car.zw), dot(p - car.xy, vec2(-car.w, car.z)));
    float under = length(max(abs(c) - vec2(1.95, 0.84), 0.0));
    float ao = 1.0 - 0.86 * (1.0 - smoothstep(0.0, 0.42, under));
    ao *= 0.55 + 0.45 * smoothstep(-8.4, -7.4, p.y);
    vec3 col = lit(base, world, n, SHARED.reach) * ao;
    float sheen = pow(1.0 - max(look.y, 0.0), 4.0) * (1.0 - gap);
    if (sheen > 0.0) {
        vec3 r = reflect(-look, normalize(n * vec3(0.4, 1.0, 0.4)));
        col += (heaven(r) * 0.30 + sunshine() * pow(max(dot(r, sun), 0.0), 24.0) * 0.9 * SHARED.reach) * sheen * ao;
    }
    vec2 q = vec2(c.x - 2.1, abs(c.y) - 0.72);
    if (q.x > 0.0) {
        float w = 0.22 + q.x * 0.30;
        if (abs(q.y) < w * 4.5) {
            float beam = exp(-(q.y * q.y) / (w * w)) * smoothstep(0.0, 0.7, q.x) / (1.0 + q.x * q.x * 0.16);
            col += base * mix(ink.rgb, vec3(1.0, 0.95, 0.85), 0.7) * beam * (mix(0.85, 0.05, light) + rev * 1.1 + kick * 0.25 * (1.0 - light));
        }
    }
    col = mix(col, shore(), shoreMix);
    col = mix(vec3(dot(col, vec3(0.30, 0.59, 0.11))), col, hued);
    COLOR_SUM = vec4(col, 1.0);
}
