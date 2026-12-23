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
// Noise that `time` moves, blended into its start in the last seconds before the clock starts over at LAP.
const float LAP = 15079.6447;    // scene.loop
float flow(vec2 p, vec2 way)
{
    float n = noise(p + way * time);
    return time > LAP - 6.0 ? mix(n, noise(p + way * (time - LAP)), smoothstep(LAP - 6.0, LAP, time)) : n;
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

void MAIN()
{
    vec3 v = normalize(dir), o = CAMERA_POSITION;
    vec3 col = sea(v);
    // The rest of the city, a long way off: domes, gables and lone columns.
    if (v.z < 0.0) {
        float invZ = 1.0 / -v.z;
        for (int k = 1; k >= 0; --k) {
            float scale = 6.0 + 3.0 * float(k);
            float y = v.y * invZ * scale;
            if (y <= -0.2 || y > 1.72) continue;
            float x = v.x * invZ * scale + float(k) * 0.4, id = floor(x), u = (fract(x) - 0.5) * 2.0;
            float sort_ = hash2(vec2(id, 5.0 + float(k))), tall = 0.30 + 0.75 * hash2(vec2(id, 8.0)) + 0.35 * float(k), au = abs(u), top;
            if (sort_ < 0.34) top = au < 0.55 ? tall + 0.30 * sqrt(max(1.0 - au * au / 0.3025, 0.0)) : au < 0.75 ? tall - 0.04 : 0.0;
            else if (sort_ < 0.70) top = au < 0.86 ? tall * 0.8 + 0.24 * (1.0 - au / 0.86) : 0.0;
            else top = abs(au - 0.45) < 0.10 ? tall * (u > 0.0 ? 1.15 : 0.7) : 0.12;
            if (y > top + 0.012) continue;
            // Gaps between the columns of its front.
            float gap = step(0.55, fract(u * 4.5 + 0.25)) * step(0.08, y) * step(y, tall * 0.62) * step(sort_, 0.70);
            float wall = smoothstep(0.012, -0.012, y - top) * (1.0 - gap * 0.55);
            col = mix(col, sea(vec3(v.x, -0.30, v.z)), wall * (0.26 + 0.24 * float(1 - k)) * smoothstep(-0.2, 0.3, y));
        }
    }
    if (v.y > 0.05) {
        vec2 p = o.xz + v.xz * (120.0 - o.y) / v.y;
        col += mix(hueC.rgb, vec3(1.0), 0.4) * net(p * 0.035) * 0.8 * smoothstep(0.10, 0.6, v.y) * mix(1.0, 0.35, light);
    }
    // Shafts of light: weighted by smoothstep(0.0, 0.22, v.y), so zero when v.y <= 0.
    if (v.y > 0.0) {
        float shaft = 0.0, jitter = fract(52.9829 * fract(dot(FRAGCOORD.xy, vec2(0.06711, 0.00584))));
        int most = 6 + detail * 5;
        float invMost = 1.0 / float(most);
        for (int i = 0; i < most; ++i) {
            float t = (float(i) + jitter) * 170.0 * invMost + 8.0;
            vec3 p = o + v * t;
            if (p.y < 0.0) break;
            float n = flow((p.xz + vec2(-0.39, -0.33) * p.y) * 0.075, vec2(0.05));
            float n2 = n * n;
            shaft += (n2 * n2) * smoothstep(-10.0, 90.0, p.y) * exp(-t * 0.006);
        }
        col += mix(hueC.rgb, vec3(1.0), 0.35) * (shaft * invMost) * mix(5.5, 1.2, light) * (1.0 + bass * 0.9) * smoothstep(0.0, 0.22, v.y);
    }
    FRAGCOLOR = vec4(col, 1.0);
}
