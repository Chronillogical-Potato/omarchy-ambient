VARYING vec3 world;
VARYING vec3 turned;
VARYING vec2 along;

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
    vec3 n = normalize(turned);
    float ringy = noise(vec2(along.y * 5.0, atan(n.z, n.x) * 1.5)) * 0.6 + noise(vec2(along.y * 17.0, atan(n.z, n.x) * 3.0)) * 0.4;
    vec3 bark = mix(mix(sky.rgb * 0.6, hueF.rgb, 0.045), mix(ink.rgb, hueF.rgb, 0.10), light) * (0.65 + 0.7 * ringy);
    vec3 toMoon = moon.xyz, toEye = normalize(CAMERA_POSITION - world);
    float lit = max(dot(n, normalize(vec3(-0.4, 0.5, 0.75))), 0.0);
    vec3 col = bark * (0.45 + 1.1 * lit);
    // The moon behind draws a line of light along the wood.
    col += mix(ink.rgb, hueB.rgb, 0.4) * pow(1.0 - max(dot(n, toEye), 0.0), 2.5) * max(dot(n, toMoon) + 0.35, 0.0) * mix(0.55, 0.25, light);
    col += hueD.rgb * exp(-max(world.y, 0.0) * 0.09) * 0.07 * (1.0 - light);
    FRAGCOLOR = vec4(dip(col, world.y), 1.0);
}
