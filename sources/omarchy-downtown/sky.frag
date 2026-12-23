VARYING vec3 dir;
const float LAP = 6283.1853;    // scene.loop: `time` starts over here
// Noise does not come round like a wave does, so MAIN paints the last seconds of a lap twice and blends.
float now;

// Whole numbers: a hash made of sines differs from pixel to pixel on Apple GPUs.
uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash(vec2 p) { ivec2 i = ivec2(floor(p * 64.0 + 0.5)); return float(scramble(uint(i.x) + scramble(uint(i.y) + 0x3c6ef372u)) >> 8) / 16777216.0; }
float noise(vec2 p)
{
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(i), hash(i + vec2(1, 0)), f.x), mix(hash(i + vec2(0, 1)), hash(i + vec2(1, 1)), f.x), f.y);
}
float fbm(vec2 p) { return noise(p) * 0.52 + noise(p * 2.1 + 7.0) * 0.28 + noise(p * 4.3 + 3.0) * 0.14 + noise(p * 8.7) * 0.06; }

vec3 paint()
{
    vec3 d = normalize(dir);
    float up = d.y;
    vec3 glow = mix(hueB.rgb, hueA.rgb, 0.5 + 0.5 * sin(atan(d.x, -d.z) * 2.0 + 0.6));
    vec3 col = sky.rgb * mix(0.55, 1.0, light);
    // The city's own light on the haze.
    col += glow * exp(-max(up, 0.0) * 7.0) * 0.34 * (1.0 - light);
    col = mix(col, mix(vec3(1.0), glow, 0.25), exp(-max(up, 0.0) * 6.0) * 0.5 * light);

    if (up > 0.02) {
        // A sheet of cloud overhead.
        vec2 p = d.xz / (up + 0.12);
        float c = smoothstep(0.42, 0.85, fbm(p * 1.5 + now * vec2(0.013, 0.007)));
        float fade = smoothstep(0.02, 0.2, up);
        col += mix(glow, sky.rgb * 2.0, 0.5) * c * fade * 0.16 * (1.0 - light);
        col = mix(col, vec3(1.0), c * fade * 0.5 * light);
        // The signal.
        vec2 q = (d.xz / up - vec2(0.12 * sin(now * 0.13), -3.1 + 0.1 * cos(now * 0.17))) / vec2(2.3, 2.6);
        vec2 uv = vec2(q.x, -q.y) + 0.5;
        if (d.z < 0.0 && all(greaterThan(uv, vec2(0.0))) && all(lessThan(uv, vec2(1.0)))) {
            vec3 m = textureLod(mask, uv, 0.0).rgb;
            float on = (0.35 + 0.65 * c) * (0.92 + 0.08 * sin(now * 9.0));
            col += hueA.rgb * (m.r * 0.9 + m.b * 0.35) * (1.0 + kick * 0.9) * on * (1.0 - light);
            col = mix(col, hueA.rgb, (m.r * 0.5 + m.b * 0.12) * on * light);
        }
    }

    vec2 cell = vec2(atan(d.x, -d.z) * 120.0, up * 150.0);
    float s = hash(floor(cell));
    float star = smoothstep(0.985, 1.0, s) * smoothstep(0.32, 0.0, length(fract(cell) - 0.5));
    col += vec3(star) * smoothstep(0.1, 0.4, up) * (1.0 - light);
    return col;
}

void MAIN()
{
    now = time;
    vec3 col = paint();
    if (time > LAP - 6.0) {
        now = time - LAP;
        col = mix(col, paint(), smoothstep(LAP - 6.0, LAP, time));
    }
    FRAGCOLOR = vec4(col, 1.0);
}
