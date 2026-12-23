VARYING vec3 dir;

// Whole numbers: a hash made of sines differs from pixel to pixel on Apple GPUs. A step along an axis adds its
// own odd number, so the eight corners of a cell share all but the last mix.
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
    // A closed path at the pace it had, and stars that twinkle in steps of 0.005: whole again wherever a scene
    // starts its clock over, if that is a multiple of 400 pi seconds of this `time`.
    float around = time * 0.005;
    vec3 drift = vec3(sin(around), 0.6 * sin(around * 2.0 + 1.0), cos(around)) * 5.8;
    float warp = fbm(d * 2.0 + drift);
    float cloud = smoothstep(0.42, 0.85, fbm(d * 2.6 + warp * 1.7 + drift));
    float vein = pow(1.0 - abs(fbm(d * 3.4 - warp * 1.3 - drift) * 2.0 - 1.0), 9.0);
    vec3 hue = mix(hueA.rgb, hueB.rgb, smoothstep(0.35, 0.65, warp));
    hue = mix(hue, hueC.rgb, smoothstep(0.45, 0.8, fbm(d * 1.4 + 9.0)));
    float gain = cloud * 0.34 + vein * 0.13 + blast * 0.12;
    vec3 col = sky.rgb * mix(0.62, 1.0, light);
    col += hue * gain * (1.0 - light);
    col = mix(col, mix(sky.rgb, hue, 0.45), clamp(gain * 1.1 * light, 0.0, 0.6));

    // Two sheets of stars, on the faces of a cube so they stay round.
    vec3 a = abs(d);
    vec2 uv = a.x > a.y && a.x > a.z ? d.yz / a.x : (a.y > a.z ? d.xz / a.y : d.xy / a.z);
    float side = a.x > a.y && a.x > a.z ? sign(d.x) : (a.y > a.z ? 3.0 * sign(d.y) : 5.0 * sign(d.z));
    for (int i = 0; i < 2; ++i) {
        vec2 g = uv * (i == 0 ? 60.0 : 110.0);
        float s = mixed(at(vec3(floor(g), side + float(i) * 11.0)));
        if (s < 0.975) continue;
        float star = smoothstep(0.32, 0.0, length(fract(g) - 0.5));
        col += vec3(star) * (0.5 + 0.5 * sin(time * (1.0 + floor(fract(s * 91.0) * 600.0) * 0.005) + s * 700.0)) * (i == 0 ? 1.5 : 0.8) * (1.0 - light);
    }
    FRAGCOLOR = vec4(col, 1.0);
}
