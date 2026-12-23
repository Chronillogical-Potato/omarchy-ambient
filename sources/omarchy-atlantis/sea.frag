VARYING vec3 dir;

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
vec3 sink(vec3 c, vec3 p)
{
    vec3 v = p - CAMERA_POSITION;
    float far = length(v);
    return mix(c, sea(v / far), 1.0 - exp(-far * far * mix(0.000050, 0.000040, light)));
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
// Everything that lights a point: the day far above, the relic between the
// columns, the lantern that follows the hand, and the ring a click sends out.
vec3 day(vec3 p, vec3 n)
{
    return mix(mix(hueC.rgb, vec3(1.0), 0.45), vec3(1.0), light) * (0.34 + 0.46 * max(n.y * 0.8 + n.z * 0.2 - n.x * 0.35, 0.0)
        + net(p.xz * 0.075 + p.y * vec2(0.05, 0.03)) * (0.15 + max(n.y, 0.0)) * 0.55) * mix(0.95, 1.12, light);
}
vec3 relic(vec3 p, vec3 n)
{
    vec3 to = vec3(0.0, 21.0, -13.0) - p;
    float d2 = dot(to, to);
    return mix(hueA.rgb, hueC.rgb, 0.25) * max(dot(n, to / sqrt(d2)) * 0.75 + 0.25, 0.0) / (1.0 + d2 * 0.0022) * beat * mix(1.15, 0.22, light);
}
vec3 lantern(vec3 p, vec3 n)
{
    vec3 to = lamp - p;
    float d2 = dot(to, to);
    return mix(hueD.rgb, vec3(1.0), 0.25) * max(dot(n, to / sqrt(d2)) * 0.8 + 0.2, 0.0) / (1.0 + d2 * 0.010) * mix(3.4, 0.8, light);
}
vec3 pulse(vec3 p)
{
    float r = distance(p, from) - age * 46.0;
    return mix(hueC.rgb, hueA.rgb, 0.4) * (exp(-r * r * 0.03) + 0.25 * exp(min(r, 0.0) * 0.08) * step(r, 0.0)) * exp(-age * 0.6) * mix(1.0, 0.5, light);
}

void MAIN()
{
    vec3 v = normalize(dir), o = CAMERA_POSITION;
    vec3 col = sea(v);
    // The rest of the city, a long way off: domes, gables and lone columns.
    if (v.z < 0.0) for (int k = 1; k >= 0; --k) {
        float x = v.x / -v.z * (6.0 + 3.0 * float(k)) + float(k) * 0.4, y = v.y / -v.z * (6.0 + 3.0 * float(k)), id = floor(x), u = (fract(x) - 0.5) * 2.0;
        float sort_ = hash2(vec2(id, 5.0 + float(k))), tall = 0.30 + 0.75 * hash2(vec2(id, 8.0)) + 0.35 * float(k), au = abs(u), top;
        if (sort_ < 0.34) top = au < 0.55 ? tall + 0.30 * sqrt(max(1.0 - au * au / 0.3025, 0.0)) : au < 0.75 ? tall - 0.04 : 0.0;
        else if (sort_ < 0.70) top = au < 0.86 ? tall * 0.8 + 0.24 * (1.0 - au / 0.86) : 0.0;
        else top = abs(au - 0.45) < 0.10 ? tall * (u > 0.0 ? 1.15 : 0.7) : 0.12;
        // Gaps between the columns of its front.
        float gap = step(0.55, fract(u * 4.5 + 0.25)) * step(0.08, y) * step(y, tall * 0.62) * step(sort_, 0.70);
        float wall = smoothstep(0.012, -0.012, y - top) * (1.0 - gap * 0.55);
        col = mix(col, sea(vec3(v.x, -0.30, v.z)), wall * (0.26 + 0.24 * float(1 - k)) * smoothstep(-0.2, 0.3, y));
    }
    if (v.y > 0.05) {
        vec2 p = o.xz + v.xz * (120.0 - o.y) / v.y;
        col += mix(hueC.rgb, vec3(1.0), 0.4) * net(p * 0.035) * 0.8 * smoothstep(0.10, 0.6, v.y) * mix(1.0, 0.35, light);
    }
    // Shafts of light: the same slanted columns wherever the look crosses them.
    float shaft = 0.0, jitter = fract(52.9829 * fract(dot(FRAGCOORD.xy, vec2(0.06711, 0.00584))));
    int most = 6 + detail * 5;
    for (int i = 0; i < most; ++i) {
        float t = (float(i) + jitter) * 170.0 / float(most) + 8.0;
        vec3 p = o + v * t;
        if (p.y < 0.0) break;
        shaft += pow(noise((p.xz + vec2(-0.39, -0.33) * p.y) * 0.075 + time * 0.05), 4.0) * smoothstep(-10.0, 90.0, p.y) * exp(-t * 0.006);
    }
    col += mix(hueC.rgb, vec3(1.0), 0.35) * shaft / float(most) * mix(5.5, 1.2, light) * (1.0 + bass * 0.9) * smoothstep(0.0, 0.22, v.y);
    FRAGCOLOR = vec4(col, 1.0);
}
