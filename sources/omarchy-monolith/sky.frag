VARYING vec3 dir;

// Whole numbers: a hash made of sines differs from pixel to pixel on Apple GPUs.
uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash(vec2 p) { ivec2 i = ivec2(floor(p * 64.0 + 0.5)); return float(scramble(uint(i.x) + scramble(uint(i.y) + 0x3c6ef372u)) >> 8) / 16777216.0; }
float noise(vec2 p)
{
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(i), hash(i + vec2(1, 0)), f.x), mix(hash(i + vec2(0, 1)), hash(i + vec2(1, 1)), f.x), f.y);
}
float fbm(vec2 p) { return noise(p) * 0.55 + noise(p * 2.1 + 7.0) * 0.3 + noise(p * 4.3 + 3.0) * 0.15; }

// How loud the music is at t, from its lowest band (0) to its highest (1).
float heard(float t)
{
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i / 4][i % 4], spectrum[j / 4][j % 4], b - float(i));
}

const float LAP = 6283.1853;    // scene.loop: `time` starts over here
void MAIN()
{
    vec3 d = normalize(dir);
    float up = d.y;
    float around = atan(d.x, -d.z);
    vec3 col = sky.rgb * mix(1.0, 0.55, smoothstep(0.0, 0.8, up) * (1.0 - light));

    // Curtains: bright at a wandering lower hem, fading upward in rays.
    for (int i = 0; i < 3; ++i) {
        float k = float(i);
        float hem = 0.10 + k * 0.085 + (fbm(vec2(around * (1.6 + k * 0.5) + time * 0.05 * (1.0 + k * 0.4), k * 9.0 + time * 0.03)) - 0.5) * 0.36;
        float rays = 0.45 + 0.9 * noise(vec2(around * (22.0 + k * 9.0) + time * 0.35, k * 5.0 + time * 0.16));
        if (time > LAP - 8.0) {
            // Noise does not come round: the last seconds blend into the first ones.
            float t = time - LAP, into = smoothstep(-8.0, 0.0, t);
            hem = mix(hem, 0.10 + k * 0.085 + (fbm(vec2(around * (1.6 + k * 0.5) + t * 0.05 * (1.0 + k * 0.4), k * 9.0 + t * 0.03)) - 0.5) * 0.36, into);
            rays = mix(rays, 0.45 + 0.9 * noise(vec2(around * (22.0 + k * 9.0) + t * 0.35, k * 5.0 + t * 0.16)), into);
        }
        float h = up - hem;
        float veil = smoothstep(-0.012, 0.03, h) * exp(-max(h, 0.0) * (6.5 - k)) * rays;
        vec3 hue = i == 0 ? hueA.rgb : (i == 1 ? hueC.rgb : hueB.rgb);
        vec3 tip = i == 0 ? hueB.rgb : (i == 1 ? hueA.rgb : hueC.rgb);
        vec3 band = mix(hue, tip, smoothstep(0.0, 0.3, h));
        float gain = (0.85 - k * 0.14) * (1.0 + storm * 0.9 + heard(k * 0.42 + 0.06) * 1.1);
        col += band * veil * gain * (1.0 - light);
        col = mix(col, band, clamp(veil * gain * 0.55 * light, 0.0, 0.7));
    }

    // Stars, denser than they are bright.
    vec2 cell = vec2(around * 130.0, up * 130.0);
    float s = hash(floor(cell));
    float star = smoothstep(0.988, 1.0, s) * smoothstep(0.34, 0.0, length(fract(cell) - 0.5));
    star *= 0.55 + 0.45 * sin(time * floor((1.0 + s * 40.0 - 39.0) * 3000.0 + 0.5) * 0.001 + s * 900.0);
    col += vec3(star) * 1.6 * smoothstep(0.02, 0.25, up) * (1.0 - light);

    col += hueA.rgb * exp(-abs(up) * 16.0) * 0.16 * (1.0 - light);
    FRAGCOLOR = vec4(col, 1.0);
}
