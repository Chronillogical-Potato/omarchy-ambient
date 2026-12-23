VARYING vec3 world;
VARYING float green;

// Whole numbers: a hash made of sines differs from pixel to pixel on Apple GPUs.
uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash2(vec2 p) { ivec2 i = ivec2(floor(p * 64.0 + 0.5)); return float(scramble(uint(i.x) + scramble(uint(i.y) + 0x3c6ef372u)) >> 8) / 16777216.0; }
float noise(vec2 p)
{
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash2(i), hash2(i + vec2(1, 0)), f.x), mix(hash2(i + vec2(0, 1)), hash2(i + vec2(1, 1)), f.x), f.y);
}

// The lay of the land: a path of sand winds in between two planted banks.
float bank(vec2 p)
{
    float off = p.x - 3.2 * sin(p.y * 0.16 + 0.9) - 1.5;
    return smoothstep(1.6, 9.5, abs(off)) * (off < 0.0 ? 1.0 : 0.72);
}
float ground(vec2 p)
{
    return -10.4 - p.y * 0.075 + bank(p) * (4.3 + 0.7 * sin(p.x * 0.45 + p.y * 0.3) + 0.4 * sin(p.y * 0.7 - p.x * 0.2));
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
    vec2 p = world.xz;
    float e = 0.12;
    float grain = noise(p * 9.0), coarse = noise(p * 1.4), ripple = sin(p.y * 3.4 + sin(p.x * 0.8) * 1.6 + coarse * 2.0);
    vec3 n = normalize(vec3(ground(p - vec2(e, 0)) - ground(p + vec2(e, 0)), 2.0 * e, ground(p - vec2(0, e)) - ground(p + vec2(0, e))));
    vec3 sand = mix(mix(sky.rgb, ink.rgb, mix(0.62, 0.20, light)), hueD.rgb, 0.30);
    sand *= 0.80 + 0.22 * grain + 0.07 * ripple + 0.10 * step(0.93, hash2(floor(p * 7.0)));
    vec3 soil = mix(hueE.rgb, mix(hueD.rgb, sky.rgb * 0.4, 0.5), 0.35) * mix(0.34, 0.62, light) * (0.70 + 0.5 * coarse);
    vec3 col = mix(sand, soil, smoothstep(0.05, 0.16, green + (coarse - 0.5) * 0.10));
    // Under the stones it is darker.
    col *= lamp(world, 0.55 + 0.45 * n.y) * (0.72 + 0.28 * n.y);
    float shade = 1.0 - 0.45 * exp(-dot((p - stand.xz) * vec2(0.17, 0.5), (p - stand.xz) * vec2(0.17, 0.5)));
    FRAGCOLOR = vec4(through(col * shade, world), 1.0);
}
