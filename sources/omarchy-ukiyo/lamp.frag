VARYING vec3 own;
VARYING vec3 face;
VARYING float far;
VARYING vec3 world_;

// The paper the print is on, the same grain over everything.
float hash2(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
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
    vec2 q = abs(face.z) > 0.5 ? own.xy : abs(face.x) > 0.5 ? own.zy : own.xz;
    vec3 paper = mix(mix(hueD.rgb, hueE.rgb, 0.25 + 0.35 * smoothstep(-0.2, 1.0, q.y)) * 1.45, mix(hueD.rgb, vec3(1.0), 0.45), light);
    paper *= 0.88 + 0.12 * sin(time * 3.0 + world_.x);
    paper *= 1.0 + kick * mix(0.45, 0.06, light);
    float frame = max(abs(q.x), abs(q.y));
    vec3 col = paper;
    if (abs(face.y) < 0.5) col = mix(col, mix(line, hueE.rgb * 0.6, 0.3), texture(mask, q * 0.42 + 0.5).r * 0.9);
    else col *= 1.15;
    col = mix(col, line, smoothstep(0.86, 0.90, frame));
    FRAGCOLOR = vec4(print_(col), 1.0);
}
