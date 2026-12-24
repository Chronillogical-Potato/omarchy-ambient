VARYING vec3 dir;

uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash(vec2 p) { ivec2 i = ivec2(floor(p + 0.5)); return float(scramble(uint(i.x) + scramble(uint(i.y) + 0x3c6ef372u)) >> 8) / 16777216.0; }
const vec3 SUN = vec3(0.62, 0.30, 0.725);
// Low sun from the side, so that it reaches both cities.
vec3 dusk() { return mix(mix(hueY.rgb, hueR.rgb, 0.22), vec3(1.0, 0.97, 0.92), light * 0.85); }
vec3 heaven(vec3 d)
{
    float up = abs(d.y), glow = max(dot(d, normalize(vec3(SUN.x, 0.0, -SUN.z))), 0.0);
    vec3 low = mix(mix(hueA.rgb, hueM.rgb, 0.35), dusk(), 0.25 + 0.6 * glow * glow);
    vec3 night = mix(low * 0.80, mix(sky.rgb * 0.8, hueA.rgb, 0.16), smoothstep(0.0, 0.55, up));
    vec3 day = mix(mix(vec3(1.0), sky.rgb, 0.4), mix(sky.rgb, hueA.rgb, 0.30), smoothstep(0.0, 0.8, up));
    return mix(night, day, light);
}
vec3 aired(vec3 c, vec3 at)
{
    vec3 off = at - CAMERA_POSITION;
    float d = length(off), a = 1.0 - exp(-pow(d * mix(0.00150, 0.0014, light), 1.7));
    vec3 h = heaven(normalize(vec3(off.x, off.y * 0.25, off.z)));
    return mix(c * mix(1.22, 1.0, light), h * mix(0.62, 1.0, light), a);
}
vec3 lit(vec3 c, vec3 n, float open, float sunny)
{
    float sun = max(dot(n, SUN), 0.0);
    vec3 shade = mix(mix(hueA.rgb, ink.rgb, 0.18) * 0.46 + 0.03, vec3(0.62, 0.66, 0.74), light);
    return c * (shade * open * (0.75 + 0.25 * abs(n.z)) + dusk() * sun * mix(1.75, 0.70, light) * sunny);
}
float noise(vec2 p)
{
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(i), hash(i + vec2(1, 0)), f.x), mix(hash(i + vec2(0, 1)), hash(i + vec2(1, 1)), f.x), f.y);
}
void MAIN()
{
    vec3 d = normalize(dir);
    vec3 col = heaven(d);
    // Sheets of high cloud, lit from below.
    float up = abs(d.y);
    vec2 p = d.xz / (up + 0.16) + vec2(sin(time * 0.002), cos(time * 0.002)) * 6.0;
    float c = noise(p * vec2(1.1, 2.2)) * 0.6 + noise(p * vec2(2.7, 5.1) + 9.0) * 0.4;
    c = smoothstep(0.46, 0.82, c) * smoothstep(0.03, 0.25, up);
    col = mix(col, mix(dusk() * 0.62 + hueM.rgb * 0.10, vec3(1.0), light), c * mix(0.42, 0.7, light));
    FRAGCOLOR = vec4(col, 1.0);
}
