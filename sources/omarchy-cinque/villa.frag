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
// Noise that `time` moves, blended into its start in the last seconds before the clock starts over at LAP.
const float LAP = 6283.1853;    // scene.loop
float flow(vec2 p, vec2 way)
{
    float n = noise(p + way * time);
    return time > LAP - 6.0 ? mix(n, noise(p + way * (time - LAP)), smoothstep(LAP - 6.0, LAP, time)) : n;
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

float line(float d, float wide) { float a = fwidth(d) + 1e-5; return 1.0 - smoothstep(wide, wide + a * 1.5, abs(d)); }
void MAIN()
{
    SHARED.reach = 1.0;
    BASE_COLOR = vec4(1.0);
}
void POST_PROCESS()
{
    vec3 n = normalize(turned), look = normalize(CAMERA_POSITION - world), glow = vec3(0.0);
    int k = int(kind.x + 0.5);
    if (k == 1 && dot(n, look) < 0.0) n = -n;
    vec2 q = spot;
    vec3 clay = mix(mix(hueF.rgb, hueD.rgb, 0.38), vec3(0.78, 0.47, 0.32), 0.55), white = mix(ink.rgb, vec3(1.0), 0.55), base;
    float near = 1.0;
    if (k == 0) {
        base = white * mix(0.80, 0.93, light) * (0.95 + 0.07 * noise(world.xy * 2.3 + world.z) - 0.05 * noise(world.xy * 14.0));
        // Weather comes up from the ground and down from the eaves.
        base *= 0.86 + 0.14 * smoothstep(0.2, 0.9, world.y + 0.3 * noise(world.xz * 3.0));
        near = 0.55 + 0.45 * smoothstep(3.12, 2.35, world.y) + step(3.2, world.y);
    } else if (k == 1) {
        base = clay * (0.50 + 0.42 * spot.y) * (0.82 + 0.3 * noise(world.xz * 9.0));
        base = mix(base, mix(hueE.rgb, ink.rgb, 0.5) * 0.45, 0.35 * smoothstep(0.55, 0.85, noise(world.xz * 1.7)));
        near = 0.35 + 0.65 * smoothstep(0.02, 0.35, min(spot.x, 1.0 - spot.x));
    } else if (k == 2) {
        vec2 b = q / vec2(0.24, 0.072);
        b.x += 0.5 * mod(floor(b.y), 2.0);
        vec2 f = abs(fract(b) - 0.5);
        float one = hash2(floor(b));
        base = mix(clay * (0.55 + 0.45 * one), white * 0.62, max(smoothstep(0.455, 0.48, f.x), smoothstep(0.40, 0.45, f.y)));
    } else if (k == 3) base = mix(clay * 0.22, sky.rgb * 0.5, 0.3) * (0.75 + 0.5 * noise(vec2(q.x * 3.0, q.y * 34.0)));
    else if (k == 4) {
        // Wrought iron: bars, rails and the mark, with the court lit behind.
        vec2 p = q - vec2(1.40, 1.36);
        vec3 court = mix(flame(), hueB.rgb, 0.28 * smoothstep(0.9, 2.4, q.y));
        float far = smoothstep(0.35, 0.55, q.y);
        base = vec3(0.0);
        glow = court * mix(mix(0.62, 1.04, far), 0.78, light) * (0.72 + 0.35 * noise(q * vec2(1.6, 2.4))) * (0.80 + 0.20 * smoothstep(2.6, 1.2, abs(p.x) * 2.0));
        glow *= 1.0 - 0.45 * smoothstep(0.55, 0.62, noise(q * 5.0)) * smoothstep(1.1, 0.5, q.y);
        glow *= 1.0 + 0.45 * bass * (1.0 - light);
        // Never thinner than a pixel and a half, fainter instead, so that they don't break up from afar.
        float px = length(vec2(dFdx(q.x), dFdy(q.x))), half_ = max(0.010, px * 0.75);
        float bars = max((1.0 - smoothstep(half_ - px * 0.5, half_ + px * 0.5, abs(fract(q.x / 0.14) - 0.5) * 0.14)) * min(1.0, 0.010 / half_ + 0.25), max(line(q.y - 0.10, 0.035), line(q.y - 2.52, 0.035)));
        vec2 cell = p / 0.108;
        float mark = 0.0, disc = smoothstep(9.9, 9.7, max(abs(cell.x), abs(cell.y)));
        vec4 m = texture(mask, vec2(cell.x / 25.0 + 0.5, cell.y / 25.0 + 0.5));
        bars *= 1.0 - disc;
        mark = max(smoothstep(0.35, 0.65, m.r), line(max(abs(cell.x), abs(cell.y)) - 9.75, 0.28));
        bars = max(bars, max(mark, max(line(p.x, 0.018) * (1.0 - disc), line(abs(p.x) - 1.38, 0.03))));
        bars = max(bars, (1.0 - disc) * max(line(abs(q.y - 1.36) - 1.053, 0.018), 0.0));
        glow *= 1.0 - bars;
        base = mix(base, sky.rgb * 0.25 + 0.02, bars);
    } else if (k == 5) {
        vec2 f = abs(fract(q / vec2(kind.y * 0.0 + 0.48, 0.42)) - 0.5);
        float frame = max(smoothstep(0.42, 0.45, f.x), smoothstep(0.42, 0.45, f.y));
        frame = max(frame, line(fract(q.x / 0.12) - 0.5, 0.05) * 0.0);
        vec3 r = reflect(-look, n);
        base = mix(sky.rgb * 0.15 + 0.01, clay * 0.20, frame);
        glow = (1.0 - frame) * (flame() * mix(0.62, 0.05, light) * (0.55 + 0.6 * noise(vec2(world.x * 3.0, world.y * 1.3))) + heaven(vec3(r.x, abs(r.y), r.z)) * 0.16);
    } else if (k == 6) base = mix(mix(hueA.rgb, hueC.rgb, 0.2) * 0.42, clay * 0.75, step(0.5, hash(floor(world.x * 0.31 + 0.2)))) * (0.9 + 0.2 * noise(q * 6.0));
    else if (k == 7) base = mix(hueD.rgb * 0.66, white * 0.7, 0.45) * (0.85 + 0.25 * noise(world.xy * 8.0));
    else if (k == 8) { base = vec3(0.1); glow = flame() * mix(1.7 + kick * 1.4 + bass, 0.55, light); }
    else if (k == 10) base = mix(hueE.rgb, vec3(0.16, 0.40, 0.12), 0.62) * 0.10;
    else if (k == 11) base = turf(world.xz);
    else if (k == 12) {
        // Rings run out from where the water falls in.
        float r = length(world.xz - vec2(10.2, 0.7)), wave = sin((abs(r - 0.76) * 34.0) - time * 9.0) * exp(-abs(r - 0.76) * 3.5) + 0.8 * (flow(world.xz * 9.0, vec2(1.0)) - 0.5);
        n = normalize(vec3(wave * 0.16, 1.0, wave * 0.12));
        vec3 r3 = reflect(-look, n);
        base = mix(hueC.rgb, hueA.rgb, 0.4) * 0.10;
        glow = heaven(vec3(r3.x, abs(r3.y), r3.z)) * (0.20 + 0.75 * pow(1.0 - max(dot(look, n), 0.0), 3.0)) + sunshine() * pow(max(dot(r3, sun), 0.0), 60.0) * SHARED.reach;
    }
    else if (k == 13) { base = mix(vec3(0.75), hueC.rgb, 0.2); glow = heaven(vec3(look.x, 0.4, look.z)) * 0.25; }
    else base = vec3(0.02) + sky.rgb * 0.15;
    near *= 0.60 + 0.40 * smoothstep(0.0, 0.5, world.y);
    vec3 col = lit(base, world, n, SHARED.reach) * near + glow;
    if (k == 6) col += pow(max(dot(reflect(-look, n), sun), 0.0), 40.0) * sunshine() * 0.4 * SHARED.reach;
    col = mix(vec3(dot(col, vec3(0.30, 0.59, 0.11))), col, hued);
    COLOR_SUM = vec4(col, 1.0);
}
