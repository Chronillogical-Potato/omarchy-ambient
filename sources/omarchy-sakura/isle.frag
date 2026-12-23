VARYING vec3 world;
VARYING vec3 turned;

// Whole numbers: a hash made of sines differs from pixel to pixel on Apple GPUs.
uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash2(vec2 p) { ivec2 i = ivec2(floor(p * 64.0 + 0.5)); return float(scramble(uint(i.x) + scramble(uint(i.y) + 0x3c6ef372u)) >> 8) / 16777216.0; }
float noise(vec2 p)
{
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash2(i), hash2(i + vec2(1, 0)), f.x), mix(hash2(i + vec2(0, 1)), hash2(i + vec2(1, 1)), f.x), f.y);
}

vec3 pond() { return mix(mix(sky.rgb * 0.5, hueB.rgb, 0.05), mix(sky.rgb, hueC.rgb, 0.25), light); }
// What is seen in the water is darker and bluer than what stands over it.
vec3 dip(vec3 c, float y) { return flip < 0.5 ? c : mix(c, pond(), 0.45 + 0.35 * smoothstep(0.0, 55.0, abs(y))); }

void MAIN()
{
    if (world.y < 0.0) discard;
    vec3 n = normalize(turned);
    float blade = noise(world.xz * vec2(5.0, 1.6) + world.y) * 0.6 + noise(world.xz * 9.0) * 0.4;
    vec3 grass = mix(mix(sky.rgb * 0.6, hueE.rgb, 0.24), mix(hueE.rgb, sky.rgb, 0.35), light) * (0.55 + 0.8 * blade);
    // The carpet of fallen petals, thickest under the crown.
    float d = length(world.xz);
    float lay = noise(world.xz * 0.5) * 0.7 + noise(world.xz * 3.5) * 0.5 + 0.55 * exp(-d * d * 0.004) - 0.72;
    vec3 fallen = mix(hueB.rgb, mix(ink.rgb, vec3(1.0), light), 0.35 + 0.3 * noise(world.xz * 8.0));
    vec3 col = mix(grass, fallen * mix(0.70, 1.0, light), smoothstep(0.0, 0.25, lay));
    col *= 0.42 + 0.72 * max(dot(n, normalize(vec3(-0.3, 0.8, 0.5))), 0.0);
    col *= 1.0 - 0.45 * exp(-d * d * 0.05);
    col = mix(col, col * 0.45, smoothstep(1.0, 0.0, world.y));
    FRAGCOLOR = vec4(dip(col, world.y), 1.0);
}
