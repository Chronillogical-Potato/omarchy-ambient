VARYING vec2 spot;
VARYING vec4 trait;
VARYING vec3 world;

// Whole numbers: a hash made of sines differs from pixel to pixel on Apple GPUs.
const uint X = 0x9e3779b1u, Y = 0x85ebca77u, Z = 0xc2b2ae3du;
float mixed(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return float((x ^ (x >> 16)) >> 8) / 16777216.0; }
uint at(vec3 whole) { ivec3 i = ivec3(whole); return uint(i.x) * X + uint(i.y) * Y + uint(i.z) * Z + 0x3c6ef372u; }
float noise(vec3 p)
{
    vec3 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    uint n = at(i);
    return mix(mix(mix(mixed(n), mixed(n + X), f.x), mix(mixed(n + Y), mixed(n + X + Y), f.x), f.y),
               mix(mix(mixed(n + Z), mixed(n + X + Z), f.x), mix(mixed(n + Y + Z), mixed(n + X + Y + Z), f.x), f.y), f.z);
}

void MAIN()
{
    float r = length(spot);
    if (r > 1.0) discard;
    vec3 p = vec3(spot * 1.7, trait.z * 5.3 + 2.0 * sin(time * 0.01));
    float n = noise(p) * 0.50 + noise(p * 2.3 + 4.0) * 0.26 + noise(p * 5.1) * 0.15 + noise(p * 11.0) * 0.09;
    // Eaten away from the outside, in lumps.
    float body = smoothstep(0.0, 0.55, n * 1.35 - r * 0.95 - 0.02);
    float thick = smoothstep(0.1, 0.9, body);
    float nearby = 1.0 / (1.0 + dot(world - vec3(0.0, 4.0, 0.0), world - vec3(0.0, 4.0, 0.0)) * 0.0011);
    vec3 hue = mix(hueG.rgb, mix(hueC.rgb, hueL.rgb, smoothstep(12.0, 40.0, world.y)), smoothstep(0.0, 26.0, length(world - vec3(0.0, 1.0, 0.0)) - 6.0));
    // Light goes through where it is thin.
    float lit = (1.0 - 0.75 * thick) * nearby * (0.9 * power + 0.5 * kick) * (side < 0.0 ? 0.62 : 0.24);
    vec3 col = sky.rgb * mix(0.30, 0.16, step(0.0, side)) + hue * lit * (0.55 + 0.9 * n);
    col = mix(col, mix(sky.rgb, hue, 0.10 + 0.35 * nearby * n), light);
    float alpha = body * (side < 0.0 ? 0.62 : 0.93 - 0.35 * light) * shown * smoothstep(8.0, 26.0, trait.w);
    FRAGCOLOR = vec4(side < 0.0 ? sqrt(clamp(col, 0.0, 1.0)) : col, alpha);
}
