VARYING vec3 dir;

// The paper the print is on, the same grain over everything.
// Whole numbers: a hash made of sines differs from pixel to pixel on Apple GPUs.
uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash2(vec2 p) { ivec2 i = ivec2(floor(p * 64.0 + 0.5)); return float(scramble(uint(i.x) + scramble(uint(i.y) + 0x3c6ef372u)) >> 8) / 16777216.0; }
float noise(vec2 p)
{
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash2(i), hash2(i + vec2(1, 0)), f.x), mix(hash2(i + vec2(0, 1)), hash2(i + vec2(1, 1)), f.x), f.y);
}
vec3 print_(vec3 c)
{
    vec2 p = FRAGCOORD.xy * (1080.0 / tallness);
    float grain = noise(p * 0.9) * 0.5 + noise(p * vec2(0.05, 0.6)) * 0.3 + noise(p * 0.012) * 0.5;
    return c * (0.90 + 0.16 * grain);
}

// A band of mist with round ends, the way prints draw it.
float band(vec2 q, vec2 at, float wide, float high)
{
    vec2 d = q - at;
    d.x = max(abs(d.x) - wide, 0.0);
    return high - length(d);
}
float hill(float x, float seed) { return noise(vec2(x * 5.0 + seed, seed)) * 0.6 + noise(vec2(x * 13.0, seed + 4.0)) * 0.3; }

// How loud the music is at t, from its lowest band (0) to its highest (1).
float heard(float t)
{
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i / 4][i % 4], spectrum[j / 4][j % 4], b - float(i));
}

void MAIN()
{
    vec3 v = normalize(dir);
    vec2 q = v.xy / max(-v.z, 0.05);
    float px = fwidth(q.y) + 1e-5;
    // Paper, with the color wiped on from the top and up from the horizon.
    vec3 paper = mix(mix(sky.rgb, hueA.rgb, 0.10) * 1.1, mix(sky.rgb, vec3(1.0), 0.15), light);
    vec3 deep = mix(sky.rgb * 0.45, mix(sky.rgb, hueA.rgb, 0.55), light);
    vec3 dawn = mix(mix(sky.rgb, hueE.rgb, 0.34), mix(sky.rgb, hueE.rgb, 0.30), light);
    vec3 col = mix(paper, deep, smoothstep(0.20, 0.66, q.y + 0.03 * noise(q * vec2(3.0, 40.0))));
    col = mix(col, dawn, smoothstep(0.24, -0.02, q.y));
    if (light < 0.5) {
        // A few stars, cut into the block.
        vec2 g = q * 26.0, id = floor(g);
        float on = step(0.90, hash2(id)) * smoothstep(0.24, 0.40, q.y);
        col = mix(col, ink.rgb, on * smoothstep(0.07, 0.03, length(fract(g) - 0.5)) * (0.5 + 0.4 * sin(time + hash2(id) * 40.0)) * (1.0 - light));
    }
    // The sun.
    vec2 s = q - sun.xy;
    float r = length(s) - sun.z;
    vec3 disc = mix(hueE.rgb, hueD.rgb, smoothstep(0.05, -0.16, s.y - 0.02) * 0.55) * mix(1.25, 1.0, light);
    col += hueE.rgb * exp(-max(r, 0.0) * 9.0) * 0.20 * (1.0 - light);
    // One cut ring for each band, as wide as it is loud.
    for (int i = 0; i < 8; ++i) {
        float f = float(i), loud = heard((f * 2.0 + 0.5) / 15.0);
        float cut = 0.0125 * smoothstep(0.08, 0.9, loud) - abs(length(s) - 0.165 - 0.030 * (f + 1.0));
        col = mix(col, disc, smoothstep(-px, px, cut) * (0.62 - f * 0.055) * smoothstep(0.03, 0.10, loud));
    }
    col = mix(col, disc, smoothstep(px, -px, r));

    // The mountain, its snow running down between the ridges.
    float x = q.x + 0.47, a = abs(x);
    float peak = min(0.335 - 0.012 * noise(vec2(q.x * 60.0, 1.0)), 0.43 * exp(-a * 2.75)) - 0.018 * noise(vec2(q.x * 22.0, 3.0)) * smoothstep(0.05, 0.3, a) - 0.03;
    float m = peak - q.y;
    vec3 stone = mix(mix(sky.rgb, hueA.rgb, 0.30), mix(hueA.rgb, sky.rgb, 0.45), light);
    stone = mix(stone, dawn, smoothstep(0.20, 0.0, q.y) * 0.85);
    float snowline = 0.215 + 0.05 * noise(vec2(x / max(0.42 - q.y, 0.05) * 9.0, 2.0)) - 0.09 * abs(noise(vec2(x / max(0.42 - q.y, 0.05) * 20.0, 8.0)) - 0.5);
    vec3 snow = mix(mix(ink.rgb, sky.rgb, 0.12), vec3(1.0), light);
    vec3 fuji = mix(stone, snow, smoothstep(-px, px, q.y - snowline));
    col = mix(col, fuji, smoothstep(-px, px, m));
    vec3 line = mix(sky.rgb * 0.25, mix(ink.rgb, hueA.rgb, 0.3), light);
    col = mix(col, line, smoothstep(px * 1.8, px * 0.6, abs(m)) * 0.8 * step(0.0, q.y));

    // Hills in front, each paler than the one before it.
    for (int i = 0; i < 3; ++i) {
        float f = float(i), h = hill(q.x * (0.7 + f * 0.25) + f * 7.0, f * 3.0 + 1.0) * (0.105 - f * 0.025) + 0.012;
        vec3 tone = mix(mix(mix(sky.rgb, hueC.rgb, 0.22 + 0.06 * f), mix(hueC.rgb, sky.rgb, 0.55 - 0.1 * f), light), dawn, 0.65 * smoothstep(h, 0.0, q.y));
        col = mix(col, tone, smoothstep(-px, px, h - q.y));
    }
    // Mist, drifting.
    vec3 white = mix(mix(sky.rgb, ink.rgb, 0.22), vec3(1.0), light);
    for (int i = 0; i < 5; ++i) {
        float f = float(i), y = 0.045 + f * 0.052 + 0.10 * step(3.0, f);
        float at = mod(f * 0.83 + time * floor((0.006 + 0.002 * f) * 6283.1853 / 3.4 + 0.5) * 3.4 / 6283.1853 + 1.5, 3.4) - 1.7;
        float b = max(band(q, vec2(at, y), 0.26 + 0.07 * sin(f * 3.0), 0.013), band(q, vec2(at + 0.17, y + 0.021), 0.17, 0.011));
        b = max(b, band(q, vec2(at - 0.20, y - 0.019), 0.14, 0.009));
        float fade = 0.88 - 0.35 * smoothstep(0.0, 0.3, abs(q.x - at));
        col = mix(col, white, smoothstep(-px, px, b) * fade);
    }
    FRAGCOLOR = vec4(print_(col), 1.0);
}
