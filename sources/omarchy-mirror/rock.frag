VARYING vec3 world;
VARYING vec3 normal_;
VARYING vec3 spot;

uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash(vec2 p) { ivec2 i = ivec2(floor(p + 0.5)); return float(scramble(uint(i.x) + scramble(uint(i.y) + 0x3c6ef372u)) >> 8) / 16777216.0; }
// Day comes in from the end of the room.
vec3 bright() { return mix(mix(mix(hueC.rgb, hueA.rgb, 0.45), ink.rgb, 0.38) * 1.02, vec3(1.0), light); }
vec3 beyond(vec3 d)
{
    float up = abs(d.y), end = max(-d.z, 0.0);
    vec3 far = mix(mix(sky.rgb, hueA.rgb, 0.42), mix(sky.rgb, hueA.rgb, 0.22), light);
    return mix(bright() * (0.80 + 0.30 * pow(end, 6.0)), far, smoothstep(0.02, 0.50, up) * mix(0.85, 0.7, light));
}
vec3 aired(vec3 c, vec3 at)
{
    vec3 off = at - CAMERA_POSITION;
    float d = length(off), a = 1.0 - exp(-pow(d * mix(0.00180, 0.0018, light), 1.35));
    return mix(c, mix(mix(sky.rgb, hueA.rgb, 0.45), bright(), smoothstep(0.35, 1.0, a) * 0.95), a);
}
vec3 warm() { return mix(mix(hueY.rgb, hueR.rgb, 0.35), vec3(1.0, 0.95, 0.88), light * 0.8); }
vec3 lit(vec3 c, vec3 n, float open)
{
    float key = max(dot(n, normalize(vec3(0.72, 0.34, 0.30))), 0.0), back = max(-n.z, 0.0) * 0.7 + 0.3;
    vec3 shade = mix(mix(mix(hueA.rgb, hueC.rgb, 0.3), ink.rgb, 0.15) * 0.52 + 0.03, vec3(0.60, 0.65, 0.72), light);
    return c * (shade * open * (0.55 + 0.6 * back) + mix(warm() * 2.25, vec3(0.72, 0.68, 0.62), light) * key * mix(open, 1.0, 0.6));
}
// Where a mirror meets the next one.
float seam(float side, float under, float half__)
{
    if (half__ > 1.5) return 1e3;
    return tan(half__) * under - side;
}
float noise(vec2 p)
{
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(i), hash(i + vec2(1, 0)), f.x), mix(hash(i + vec2(0, 1)), hash(i + vec2(1, 1)), f.x), f.y);
}
void MAIN()
{
    vec3 n = normalize(normal_);
    float h = spot.y + noise(spot.xz * 0.5) * 1.2;
    float layer = noise(vec2(h * 1.6, 3.0)) * 0.55 + noise(vec2(h * 5.0, 9.0)) * 0.25 + noise(spot.xz * 2.5 + h) * 0.20;
    vec3 rock = mix(mix(mix(hueR.rgb, hueY.rgb, 0.52), vec3(0.50, 0.40, 0.34), 0.40), sky.rgb, 0.25) * (0.40 + 0.95 * layer);
    rock = mix(rock, mix(vec3(0.72, 0.45, 0.33), hueR.rgb, 0.2) * (0.7 + 0.5 * layer), light);
    FRAGCOLOR = vec4(aired(lit(rock, n, 0.8), world), 1.0);
}
