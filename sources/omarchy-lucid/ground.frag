VARYING vec3 world;
VARYING vec3 turned;
VARYING vec2 spot;
VARYING vec2 tile;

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

float in_(float x, float a, float b, float w) { return clamp((x - a) / w + 0.5, 0.0, 1.0) * clamp((b - x) / w + 0.5, 0.0, 1.0); }

void MAIN()
{
    // From the middle of the block; the streets' middles are 32 away.
    vec2 p = abs(spot), w = fwidth(spot) * 1.2 + 1e-4;
    float ww = max(w.x, w.y), far = max(p.x, p.y), low = min(p.x, p.y);
    vec3 n = normalize(turned);
    float road = clamp((far - 27.0) / ww + 0.5, 0.0, 1.0);
    // Setts, by the row.
    vec2 g = spot / vec2(0.55, 0.36);
    g.x += 0.5 * mod(floor(g.y), 2.0);
    float near = 1.0 - smoothstep(0.10, 0.45, ww);
    float sett = hash(floor(g));
    vec2 f = abs(fract(g) - 0.5);
    float gap = smoothstep(0.38, 0.5, max(f.x, f.y));
    vec3 stone = mix(mix(sky.rgb, ink.rgb, 0.22), vec3(0.50, 0.51, 0.54), light);
    vec3 col = stone * (0.72 + near * (0.35 * (sett - 0.5) - 0.35 * gap));
    vec3 walk = mix(mix(sky.rgb, ink.rgb, 0.36), vec3(0.72, 0.71, 0.69), light);
    vec2 slab = abs(fract(spot / 1.4) - 0.5);
    walk *= 1.0 - 0.18 * near * smoothstep(0.46, 0.5, max(slab.x, slab.y));
    col = mix(walk, col, road);
    // The curb.
    col = mix(col, walk * 1.25, in_(far, 26.8, 27.05, ww));
    // Paint: zebra crossings at the corners, a broken line along the middle.
    vec3 paint = mix(ink.rgb * 0.75, vec3(0.94), light);
    float zebra = road * in_(low, 21.2, 24.6, ww) * step(27.0, far) * step(low, 27.0);
    float across = p.x > p.y ? spot.x : spot.y;
    zebra *= in_(fract(abs(across) / 1.25), 0.05, 0.55, ww / 1.25);
    float along_ = p.x > p.y ? spot.y : spot.x;
    float dash = in_(far, 31.88, 33.0, ww) * step(low, 19.0) * in_(fract(along_ / 6.4), 0.1, 0.55, ww / 6.4);
    col = mix(col, paint, max(zebra, dash) * 0.82);
    // Under the mark and in yards.
    float open = 0.36 + 0.30 * road;
    vec3 c = lit(col, n, open, 0.12);
    // Lamps along the walks, and what the shops throw out.
    vec2 q = vec2(far - 26.0, mod(along_ + 8.0, 16.0) - 8.0);
    float pool = exp(-dot(q, q) * 0.035) + 0.5 * exp(-abs(far - 24.5) * 0.7);
    c += col * hueY.rgb * pool * mix(2.1, 0.0, light) * step(low, 27.0) * (1.0 + 0.6 * kick);
    FRAGCOLOR = vec4(aired(c, world), 1.0);
}
