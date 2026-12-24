VARYING vec3 world;
VARYING vec3 turned;
VARYING vec4 trait;
VARYING vec2 spot;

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

void MAIN()
{
    float part = floor(trait.x + 0.5), r = fract(trait.y * 17.0);
    vec3 n = normalize(turned), toEye = normalize(CAMERA_POSITION - world);
    vec3 paint = r < 0.30 ? ink.rgb * 0.75 : r < 0.55 ? sky.rgb * 0.55 + 0.03 : r < 0.72 ? hueR.rgb * 0.7 : r < 0.88 ? hueA.rgb * 0.6 : hueG.rgb * 0.6;
    vec3 col = paint, glow = vec3(0.0);
    float shine = 0.6;
    if (part > 0.5 && part < 1.5) { col = sky.rgb * 0.15 + 0.02; shine = 1.0; }
    if (part > 1.5 && part < 2.5) { col = vec3(0.03); shine = 0.0; }
    if (part > 2.5) {
        float lamp = smoothstep(0.55, 0.62, abs(spot.x)) * smoothstep(0.98, 0.92, abs(spot.x)) * smoothstep(0.35, 0.45, spot.y);
        glow = (part < 3.5 ? mix(hueY.rgb, vec3(1.0), 0.6) : hueR.rgb) * lamp * (0.15 + 1.6 * trait.w);
    }
    vec3 c = lit(col, n, 0.62, 0.35);
    c += heaven(reflect(-toEye, n)) * shine * (0.10 + 0.6 * pow(1.0 - max(dot(n, toEye), 0.0), 3.0));
    FRAGCOLOR = vec4(aired(c, world) + glow, 1.0);
}
