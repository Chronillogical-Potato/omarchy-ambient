VARYING vec3 world;

// Whole numbers: a hash made of sines differs from pixel to pixel on Apple GPUs.
uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash2(vec2 p) { ivec2 i = ivec2(floor(p * 64.0 + 0.5)); return float(scramble(uint(i.x) + scramble(uint(i.y) + 0x3c6ef372u)) >> 8) / 16777216.0; }
float noise(vec2 p)
{
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash2(i), hash2(i + vec2(1, 0)), f.x), mix(hash2(i + vec2(0, 1)), hash2(i + vec2(1, 1)), f.x), f.y);
}

// Shared by every shader of this scene. The sea along a look, brightest above
// and behind the temple.
vec3 sea(vec3 d)
{
    float up = smoothstep(-0.35, 0.85, d.y);
    vec3 dark = mix(mix(sky.rgb, hueA.rgb, 0.10) * 0.55, mix(sky.rgb, hueC.rgb, 0.50), up * up);
    dark += mix(hueC.rgb, hueA.rgb, 0.35) * exp(-dot(d.xy - vec2(0.0, 0.16), (d.xy - vec2(0.0, 0.16)) * vec2(2.2, 5.0))) * 0.30 * step(d.z, 0.0);
    vec3 pale = mix(mix(sky.rgb, hueC.rgb, 0.52), mix(sky.rgb, hueC.rgb, 0.12), smoothstep(-0.3, 0.7, d.y));
    return mix(dark, pale, light);
}
float net(vec2 p)
{
    p = mod(p, 6.2832) - 250.0;
    vec2 i = p;
    float c = 1.0;
    for (int n = 0; n < 4; ++n) {
        float t = time * 0.55 * (1.0 - 3.5 / float(n + 1));
        i = p + vec2(cos(t - i.x) + sin(t + i.y), sin(t - i.y) + cos(t + i.x));
        c += 1.0 / length(vec2(p.x / (sin(i.x + t) / 0.005), p.y / (cos(i.y + t) / 0.005)));
    }
    return min(pow(abs(1.17 - pow(c / 4.0, 1.4)), 8.0), 1.6);
}
vec3 day(vec3 p, vec3 n)
{
    return mix(mix(hueC.rgb, vec3(1.0), 0.45), vec3(1.0), light) * (0.34 + 0.46 * max(n.y * 0.8 + n.z * 0.2 - n.x * 0.35, 0.0)
        + net(p.xz * 0.075 + p.y * vec2(0.05, 0.03)) * (0.15 + max(n.y, 0.0)) * 0.55) * mix(0.95, 1.12, light);
}
vec3 relic(vec3 p, vec3 n)
{
    vec3 to = vec3(0.0, 21.0, -13.0) - p;
    float d2 = dot(to, to);
    return mix(hueA.rgb, hueC.rgb, 0.25) * max(dot(n, to * inversesqrt(d2)) * 0.75 + 0.25, 0.0) / (1.0 + d2 * 0.0022) * beat * mix(1.15, 0.22, light);
}
vec3 lantern(vec3 p, vec3 n)
{
    vec3 to = lamp - p;
    float d2 = dot(to, to);
    return mix(hueD.rgb, vec3(1.0), 0.25) * max(dot(n, to * inversesqrt(d2)) * 0.8 + 0.2, 0.0) / (1.0 + d2 * 0.010) * mix(3.4, 0.8, light);
}
vec3 pulse(vec3 p)
{
    if (age > 20.0) return vec3(0.0);
    float r = distance(p, from) - age * 46.0;
    if (r > 18.0 || r < -140.0) return vec3(0.0);
    return mix(hueC.rgb, hueA.rgb, 0.4) * (exp(-r * r * 0.03) + 0.25 * exp(min(r, 0.0) * 0.08) * step(r, 0.0)) * exp(-age * 0.6) * mix(1.0, 0.5, light);
}

float dune(vec2 p)
{
    float bend = noise(p * 0.03) * 9.0;
    return noise(p * 0.045) * 4.0 + sin(p.y * 0.75 + bend + noise(p * 0.16) * 2.4) * 0.30 + noise(p * 1.3) * 0.12;
}

void MAIN()
{
    vec3 v = world - CAMERA_POSITION;
    float far2 = dot(v, v);
    float fog = exp(-far2 * mix(0.000050, 0.000040, light));
    vec3 seaCol = sea(v * inversesqrt(max(far2, 1e-6)));
    // Beyond 460 m underwater fog absorbs >99.985% of floor detail (<0.04/255).
    if (fog < 0.00015) {
        FRAGCOLOR = vec4(seaCol, 1.0);
        return;
    }

    vec2 p = world.xz;
    float h = dune(p);
    vec3 n = normalize(vec3(h - dune(p + vec2(0.35, 0.0)), 0.35, h - dune(p + vec2(0.0, 0.35))));
    vec3 own = mix(mix(sky.rgb, hueD.rgb, 0.24) + ink.rgb * 0.14, mix(sky.rgb, hueD.rgb, 0.24), light) * (0.85 + 0.25 * noise(p * 5.0));
    // A paved way to the temple, half buried (zero outside |x| < 47.7, y < 80).
    if (p.y < 80.0 && abs(p.x) < 47.7) {
        float bare = smoothstep(0.42, 0.58, noise(p * 0.10 + 4.0) + 0.42 - abs(p.x) * 0.021) * smoothstep(80.0, 40.0, p.y);
        if (bare > 0.0) {
            vec2 slab = vec2(p.x / 5.0 + 0.5 * mod(floor(p.y / 5.0), 2.0), p.y / 5.0), f = abs(fract(slab) - 0.5);
            vec3 stone = mix(mix(sky.rgb, ink.rgb, 0.34), mix(sky.rgb, ink.rgb, 0.26), light) * (0.7 + 0.45 * hash2(floor(slab)));
            stone *= 1.0 - 0.6 * smoothstep(0.455, 0.485, max(f.x, f.y));
            own = mix(own, stone, bare);
            n = normalize(mix(n, vec3(0.0, 1.0, 0.0), bare * 0.8));
        }
    }
    vec3 col = own * (day(world, n) * 1.25 + relic(world, n) * 1.6 + lantern(world, n));
    vec2 td = (p - vec2(0.0, -16.0)) * vec2(0.030, 0.055);
    float d2 = dot(td, td);
    if (d2 < 12.0) col *= 1.0 - 0.35 * exp(-d2);
    FRAGCOLOR = vec4(mix(col + pulse(world) * 0.7, seaCol, 1.0 - fog), 1.0);
}
