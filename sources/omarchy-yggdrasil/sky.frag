VARYING vec3 dir;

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
float fbm(vec3 p) { return noise(p) * 0.53 + noise(p * 2.07) * 0.28 + noise(p * 4.1) * 0.14 + noise(p * 8.3) * 0.05; }

void MAIN()
{
    vec3 d = normalize(dir);
    // A closed path, whole again wherever the clock starts over.
    float around = time * 0.006;
    vec3 drift = vec3(sin(around), 0.6 * sin(around * 2.0 + 1.0), cos(around)) * 4.0;
    float warp = fbm(d * 2.2 + drift);
    float cloud = fbm(d * 3.1 + warp * 2.1 + drift.zxy);
    float bank = smoothstep(0.34, 0.74, cloud);
    float vein = pow(1.0 - abs(noise(d * 6.0 - warp * 4.0) * 2.0 - 1.0), 7.0);

    // The tree lights them: green low by the trunk, blue up by the crown.
    float near = max(dot(d, heart), 0.0), over = max(dot(d, crown), 0.0);
    float low = pow(near, 9.0), high = pow(over, 6.0);
    vec3 hue = mix(hueC.rgb, hueG.rgb, clamp(low * 1.3, 0.0, 1.0));
    hue = mix(hue, hueL.rgb, clamp(high * 0.9 - low * 0.8, 0.0, 1.0));
    hue = mix(hue, hueM.rgb, smoothstep(0.48, 0.68, warp) * (0.04 + 0.45 * high) * (1.0 - low));
    float lit = 0.10 + 0.62 * low * power + 0.75 * high * power + 0.10 * energy + 0.16 * kick * low;
    vec3 col = sky.rgb * 0.40 + hue * lit * (0.10 + 1.05 * bank * bank) + hue * vein * bank * lit * 0.35;
    vec3 paper = mix(sky.rgb, mix(sky.rgb, hue, 0.55), clamp((0.12 + lit) * bank + vein * bank * 0.1, 0.0, 0.75));
    // It is kept in eight bits: without grain the dark would show steps. How clear the sky is goes along for the stars.
    float grain = (mixed(uint(gl_FragCoord.x) * X + uint(gl_FragCoord.y) * Y) - 0.5) / 255.0;
    FRAGCOLOR = vec4(sqrt(clamp(mix(col, paper, light), 0.0, 1.0)) + grain, 1.0);
}
