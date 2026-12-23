VARYING vec3 way;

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

void MAIN()
{
    vec3 d = normalize(way), col = heaven(d);
    // Long thin clouds that take the color of the low sun.
    vec2 q = d.xz / (0.12 + max(d.y, 0.0));
    float c = noise(q * vec2(0.55, 1.6) + vec2(time * 0.012, 0.0)) * 0.6 + noise(q * vec2(1.4, 4.1) + vec2(time * 0.02, 3.0)) * 0.4;
    c = smoothstep(0.50, 0.95, c) * smoothstep(0.12, 0.32, d.y);
    col = mix(col, mix(mix(hueB.rgb, hueD.rgb, 0.45) * 0.85, vec3(1.0, 0.98, 0.95), light), c * mix(0.42, 0.7, light));
    // Stars, where it is dark enough for them.
    vec2 g = vec2(atan(d.x, d.z) * 60.0, d.y * 70.0), i = floor(g);
    float h = hash2(i);
    float star = step(0.965, h) * smoothstep(0.09, 0.0, length(fract(g) - 0.5 - 0.6 * (vec2(fract(h * 91.0), fract(h * 57.0)) - 0.5)));
    col += ink.rgb * star * (0.5 + 0.5 * sin(time * (1.0 + h) + h * 90.0)) * smoothstep(0.15, 0.5, d.y) * (1.0 - light) * (1.0 - c);
    // A bay below, wider than it could be so that it clears the wall.
    const float H = 0.074;
    float a = atan(d.x, d.z), e = d.y, soft = fwidth(e) + 1e-5;
    vec3 haze = heaven(vec3(d.x, 0.04, d.z)), low = mix(hueA.rgb * 0.22 + sky.rgb * 0.42, mix(hueA.rgb, hueC.rgb, 0.5) * 0.62, light);
    // One tall mountain with snow on it, and the range it stands in.
    float m = abs(a + 1.95), cone = 0.150 * pow(max(1.0 - m / 0.50, 0.0), 1.75) - 0.004 * smoothstep(0.03, 0.0, m), range = 0.050 * noise(vec2(a * 2.6 + 9.0, 1.5)) + 0.022 * noise(vec2(a * 9.0, 5.5)) + 0.008 * noise(vec2(a * 31.0, 2.5)) - 0.020;
    vec3 rock = mix(haze, low, mix(0.62, 0.50, light));
    float cut = 0.066 + 0.030 * noise(vec2(a * 34.0, 7.5)) + 0.016 * noise(vec2(a * 90.0, 3.5));
    vec3 peak = mix(rock, mix(haze, mix(ink.rgb, vec3(1.0), 0.6), mix(0.45, 0.85, light)), smoothstep(-0.004, 0.004, e - H - cut));
    peak *= 0.93 + 0.14 * smoothstep(-0.02, 0.02, a + 1.95 + 0.05 * (noise(vec2(a * 40.0, e * 60.0)) - 0.5));
    col = mix(col, peak, smoothstep(soft, -soft, e - H - cone));
    col = mix(col, mix(haze, low, mix(0.74, 0.62, light)) * (0.94 + 0.12 * noise(vec2(a * 40.0, e * 160.0))), smoothstep(soft, -soft, e - H - range) * step(0.0, range + 0.03));
    // The water: the sky again, laid flat and drawn out into streaks.
    float deep = clamp((H - e) / H, 0.0, 1.0), sea = smoothstep(soft, -soft, e - H);
    float streak = noise(vec2(a * mix(420.0, 90.0, deep), (H - e) * mix(3800.0, 900.0, deep) + time * 0.5));
    vec3 water = heaven(vec3(d.x, 0.03 + 0.55 * deep, d.z)) * mix(0.74, 0.80, light) + mix(hueC.rgb, hueA.rgb, 0.6) * 0.05;
    water *= 0.90 + 0.20 * streak;
    float path = exp(-pow((a - atan(sun.x, sun.z)) / 0.30, 2.0));
    water += sunshine() * path * smoothstep(0.62, 0.95, streak) * 0.7;
    col = mix(col, water, sea);
    // Islands, one behind another, each with its reflection.
    for (int i = 0; i < 3; ++i) {
        float f = float(i), foot = H - 0.007 - 0.013 * f, wide = 2.3 - 0.35 * f;
        float bump = noise(vec2(a * wide + 3.7 * f + 1.3, 11.5 + 7.0 * f)), high = max(bump - 0.52, 0.0) * (0.120 - 0.012 * f);
        high *= 0.72 + 0.40 * noise(vec2(a * 13.0, 3.5 + f)) + 0.10 * noise(vec2(a * 60.0, 8.5 + f));
        vec3 land = mix(haze, mix(low, shore(), 0.35 + 0.25 * f), 0.55 + 0.16 * f) * (0.86 + 0.26 * noise(vec2(a * 70.0, e * 420.0)));
        float up = e - foot;
        col = mix(col, land * 0.80, smoothstep(soft, -soft, -up * 1.5 - high) * step(up, 0.0) * step(0.0005, high) * 0.62);
        col = mix(col, land, smoothstep(soft, -soft, up - high) * step(0.0, up) * step(0.0005, high));
    }
    // The near shore: woods, one row of round crowns before another down to the
    // wall, and the houses of a town among them.
    float crest = -0.004 + 0.048 * smoothstep(0.20, 0.82, noise(vec2(a * 2.4 + 4.0, 21.5))) + 0.007 * noise(vec2(a * 8.0, 13.5));
    if (e < crest + 0.016) for (int i = 0; i < 13; ++i) {
        float t = float(i) / 12.0, many = mix(190.0, 78.0, t), r = 0.5 / many;
        float foot = mix(crest, -0.016, t) + 0.007 * (noise(vec2(a * 6.0 + 9.0 * t, 40.5 + float(i))) - 0.5);
        if (e > foot + r * 2.4 || e < foot - r * 9.0) continue;
        float x = a * many + 7.3 * float(i), id = floor(x), h = hash2(vec2(id, float(i) + 80.0)), h2 = fract(h * 61.7);
        vec2 p = vec2((fract(x) - 0.5) * 2.0, (e - foot) / r);
        float aa = soft / r * 1.2, far = (1.0 - t) * mix(0.34, 0.42, light);
        // Between the crowns the wood is dark.
        col = mix(col, mix(shore() * 0.52, haze, far), smoothstep(aa, -aa, p.y - 0.35));
        float town = smoothstep(0.50, 0.72, noise(vec2(a * 3.6 + 2.0, 31.5 + 2.0 * t))) * smoothstep(0.0, 0.2, t) * smoothstep(1.05, 0.7, t);
        if (h < 0.46 * town) {
            float wide = 0.62 + 0.2 * h2, wall = max(abs(p.x) - wide, p.y - 0.75), roof = max(p.y - 0.75 - (wide + 0.12 - abs(p.x)) * 0.75, 0.75 - p.y);
            vec3 plaster = mix(ink.rgb, vec3(1.0), 0.5) * mix(0.15, 0.80, light), tile = mix(hueF.rgb, hueD.rgb, 0.4) * mix(0.12, 0.60, light);
            col = mix(col, mix(plaster, haze, far), smoothstep(aa, -aa, wall));
            col = mix(col, mix(tile, haze, far), smoothstep(aa, -aa, roof));
            vec2 pane = abs(vec2(abs(p.x) - 0.30, p.y - 0.32)) - vec2(0.13, 0.17);
            col += (flame() * 1.5 * step(0.25, h2) * (1.0 - light) - col * 0.6 * light) * smoothstep(aa, -aa, max(pane.x, pane.y));
        } else {
            float crown = length(p * vec2(1.0 / (0.98 + 0.25 * h2), 1.0 / (0.95 + 0.75 * h))) - 1.0 + 0.10 * (noise(vec2(x * 7.0, e * many * 7.0)) - 0.5);
            float flowers = step(0.60, 0.62 * noise(vec2(a * 9.0, 5.0 * t + 50.0)) + 0.40 * h2);
            vec3 leaf = mix(shore() * (0.80 + 0.45 * h), mix(hueB.rgb, hueF.rgb, 0.4) * mix(0.30, 0.88, light), 0.85 * flowers);
            leaf *= 0.62 + 0.42 * clamp(p.y, 0.0, 1.4) + 0.14 * p.x * sign(-sin(a + 0.89)) + 0.22 * (noise(vec2(x * 9.0, e * many * 18.0)) - 0.5);
            col = mix(col, mix(leaf, haze, far), smoothstep(aa, -aa, crown));
        }
    }
    FRAGCOLOR = vec4(col, 1.0);
}
