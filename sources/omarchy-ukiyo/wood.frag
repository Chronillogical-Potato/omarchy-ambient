VARYING vec3 own;
VARYING vec3 turned;
VARYING vec3 world;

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

void MAIN()
{
    vec3 line = mix(sky.rgb * 0.22, mix(ink.rgb, hueA.rgb, 0.2), light);
    if (outline > 0.0) { FRAGCOLOR = vec4(line, 1.0); return; }
    vec3 n = normalize(turned);
    vec3 red = mix(hueE.rgb * mix(0.95, 1.0, light), line, dark * 0.86);
    // Two tones and no more, with the grain of the block in them.
    float lit = dot(n, normalize(vec3(0.35, 0.5, 0.7)));
    vec3 col = red * mix(0.55, 1.0, smoothstep(0.22, 0.26, lit + 0.10 * noise(vec2(own.x * 6.0, world.y * 0.5))));
    col = mix(col, line, smoothstep(5.5, 3.5, world.y + noise(world.xz + world.y) * 2.0) * (1.0 - dark) * 0.75);
    if (plaque > 0.5 && n.z > 0.5) {
        vec2 q = own.xy * vec2(0.62, 0.62);
        float m = texture(mask, q + 0.5).r;
        col = mix(line, mix(hueD.rgb * 1.25, hueD.rgb, light), max(m, smoothstep(0.86, 0.90, max(abs(own.x), abs(own.y)))));
    }
    FRAGCOLOR = vec4(print_(col), 1.0);
}
