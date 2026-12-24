VARYING vec3 world;
VARYING vec3 normal_;
VARYING vec4 trait;
VARYING vec2 spot;
VARYING vec3 cut;
VARYING float roof;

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
float in_(float x, float a, float b, float w) { return clamp((x - a) / w + 0.5, 0.0, 1.0) * clamp((b - x) / w + 0.5, 0.0, 1.0); }

void MAIN()
{
    float edge = seam(abs(cut.x), cut.y, cut.z);
    if (edge < 0.0) discard;
    float house = floor(trait.x + 0.5), seed = house / 997.0, kind = floor(trait.y + 0.5);  // whole again after the trip
    vec3 n = normalize(normal_), toEye = normalize(CAMERA_POSITION - world);
    vec2 w = fwidth(spot) * 1.2 + 1e-4;
    vec3 wall = mix(mix(sky.rgb, ink.rgb, 0.42 + 0.34 * fract(seed * 7.0)), mix(vec3(0.80), warm(), 0.35), 0.10 + 0.25 * light);
    if (kind == 1.0) wall = mix(wall, hueR.rgb, 0.30);
    if (kind == 3.0) wall = mix(wall, hueY.rgb, 0.28);
    vec3 glass = mix(sky.rgb * 0.35, beyond(reflect(-toEye, n)), 0.42 + 0.3 * light);
    vec3 col = wall, glow = vec3(0.0);
    if (roof < 0.5) {
        // Storeys of 3.4, bays by the kind of house.
        float bay = kind < 1.0 ? 1.5 : kind < 2.0 ? 2.6 : kind < 3.0 ? 1.1 : 3.4, fl = spot.y / 3.4, bx = spot.x / bay + 0.5;
        vec2 ww = vec2(w.x / bay, w.y / 3.4);
        float pane = kind < 1.0 ? in_(fract(bx), 0.12, 0.88, ww.x) * in_(fract(fl), 0.16, 0.94, ww.y)
                   : kind < 2.0 ? in_(fract(bx), 0.28, 0.72, ww.x) * in_(fract(fl), 0.25, 0.80, ww.y)
                   : kind < 3.0 ? in_(fract(bx), 0.30, 1.0, ww.x)
                   : in_(fract(fl), 0.38, 0.92, ww.y) * in_(fract(bx), 0.03, 0.97, ww.x);
        float even = kind < 1.0 ? 0.59 : kind < 2.0 ? 0.24 : kind < 3.0 ? 0.70 : 0.51;
        pane = mix(pane, even, smoothstep(0.35, 0.9, max(ww.x, ww.y)));
        float id = hash(vec2(floor(bx) + house, floor(fl)));
        col = mix(wall, glass, pane);
        float on = step(mix(0.72, 0.96, light) - 0.2 * energy, id);
        on = mix(on, 0.25, smoothstep(0.5, 1.2, max(ww.x, ww.y)) * (1.0 - light));
        glow = mix(hueY.rgb, hueR.rgb, 0.15 + 0.2 * fract(id * 31.0)) * pane * on * (0.75 + 0.7 * kick) * mix(1.0, 0.2, light);
    }
    else {
        // What stands on a roof: a rim, tanks and vents, some of it lit from inside.
        vec2 cell = floor(spot / 2.6), in2 = abs(fract(spot / 2.6) - 0.5);
        float id = hash(cell + house), box = step(0.62, id) * step(max(in2.x, in2.y), 0.36);
        float far = smoothstep(0.3, 1.0, max(w.x, w.y) / 2.6);
        col = wall * mix(mix(0.62, 1.15 - 0.6 * fract(id * 17.0), box), 0.7, far);
        col *= mix(1.0, 0.55 + 0.45 * step(0.36, max(in2.x, in2.y)), (1.0 - box) * step(0.62, id) * (1.0 - far));
        glow = mix(hueY.rgb, hueR.rgb, 0.3) * box * step(0.93, id) * (1.0 - far) * mix(0.9, 0.1, light);
    }
    vec3 c = lit(col, n, 0.35 + 0.65 * trait.w);
    c = aired(c, world) + glow * exp(-distance(world, CAMERA_POSITION) * 0.0030);
    // Light runs along the edges of the mirrors.
    c += mix(bright(), warm(), 0.3) * exp(-edge * edge * 0.9) * mix(0.55, 0.0, light) * smoothstep(1.5, 1.2, cut.z);
    FRAGCOLOR = vec4(c, 1.0);
}
