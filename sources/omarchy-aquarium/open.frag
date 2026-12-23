VARYING vec3 way;

// Whole numbers: a hash made of sines differs from pixel to pixel on Apple GPUs.
uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash2(vec2 p) { ivec2 i = ivec2(floor(p * 64.0 + 0.5)); return float(scramble(uint(i.x) + scramble(uint(i.y) + 0x3c6ef372u)) >> 8) / 16777216.0; }
float noise(vec2 p)
{
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash2(i), hash2(i + vec2(1, 0)), f.x), mix(hash2(i + vec2(0, 1)), hash2(i + vec2(1, 1)), f.x), f.y);
}

// Light through ripples: a net of bright lines.
float net(vec2 p)
{
    p = mod(p, 6.2832) - 250.0;
    vec2 i = p;
    float c = 1.0;
    for (int n = 0; n < 4; ++n) {
        float t = time * 0.6 * (1.0 - 3.5 / float(n + 1));
        i = p + vec2(cos(t - i.x) + sin(t + i.y), sin(t - i.y) + cos(t + i.x));
        c += 1.0 / length(vec2(p.x / (sin(i.x + t) / 0.005), p.y / (cos(i.y + t) / 0.005)));
    }
    return min(pow(abs(1.17 - pow(c / 4.0, 1.4)), 8.0), 1.5);
}
// What falls on a point that faces up this much, 0..1.
vec3 lamp(vec3 p, float up)
{
    vec3 tint = mix(mix(hueC.rgb, vec3(1.0), 0.80), vec3(1.0), light);
    float deep = clamp((p.y + 11.0) / 22.0, 0.0, 1.0);
    return tint * (mix(0.80, 1.25, deep) * mix(0.62, 1.0, up) + net(p.xz * 0.20 + p.y * 0.06) * up * mix(1.0, 0.32, light))
        * mix(1.55, 1.04, light) * (1.0 + (kick * 0.28 + bass * 0.18) * mix(1.0, 0.3, light));
}
// Open water in a direction.
vec3 open_(vec3 d)
{
    float up = clamp(d.y * 1.5 + 0.52, 0.0, 1.0);
    float sun = exp(-dot(d.xy - vec2(0.10, 0.30), d.xy - vec2(0.10, 0.30)) * 5.0);
    vec3 dark = mix(mix(sky.rgb, hueA.rgb, 0.22) * 0.92, mix(sky.rgb, hueC.rgb, 0.70), up * up) + mix(hueC.rgb, vec3(1.0), 0.25) * sun * 0.42;
    vec3 pale = mix(mix(sky.rgb, hueC.rgb, 0.46), mix(sky.rgb, hueC.rgb, 0.16), up) + sun * 0.05;
    return mix(dark, pale, light);
}
vec3 through(vec3 c, vec3 p)
{
    vec3 d = p - CAMERA_POSITION;
    float far = length(d);
    return mix(c, open_(d / far), 1.0 - exp(-max(far - 17.0, 0.0) * mix(0.015, 0.014, light)));
}

void MAIN()
{
    vec3 d = normalize(way), eye = CAMERA_POSITION;
    vec3 col = open_(d);
    // Woods of weed, out of reach.
    for (int k = 0; k < 2; ++k) {
        float x = d.x * (9.0 + 5.0 * float(k)) + float(k) * 7.0;
        float stand = noise(vec2(x * 0.7, 3.0)) * 0.20 + noise(vec2(x * 5.0 + sin(time * 0.4 + d.y * 9.0) * 0.25, 8.0)) * 0.10;
        float top = -0.30 + stand + 0.22 * smoothstep(0.10, 0.60, abs(d.x - 0.06)) - 0.06 * float(k);
        col = mix(col, mix(open_(vec3(d.x, -0.35, d.z)), hueE.rgb, 0.16), smoothstep(0.03, -0.05, d.y - top) * (0.32 + 0.16 * float(k)));
    }
    // The surface from below.
    if (d.y > 0.02) {
        vec2 p = eye.xz + d.xz * (12.5 - eye.y) / d.y;
        float far = length(p - eye.xz), wave = net(p * 0.11);
        float shown = smoothstep(130.0, 30.0, far);
        col += mix(mix(hueC.rgb, vec3(1.0), 0.55), vec3(1.0), light) * (wave * 0.55 + 0.10) * shown * mix(1.0, 0.45, light);
    }
    FRAGCOLOR = vec4(col, 1.0);
}
