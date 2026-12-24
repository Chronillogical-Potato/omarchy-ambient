VARYING vec3 world;
VARYING vec3 turned;
VARYING vec4 trait;
VARYING vec2 spot;
VARYING float along;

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

// 1 inside [a, b], as sharp as the pixels allow.
float in_(float x, float a, float b, float w) { return clamp((x - a) / w + 0.5, 0.0, 1.0) * clamp((b - x) / w + 0.5, 0.0, 1.0); }

void MAIN()
{
    float part = floor(trait.x + 0.5), seed = trait.z, mark_ = trait.w, y = spot.y;
    vec3 n = normalize(turned), toEye = normalize(CAMERA_POSITION - world);
    vec2 w = max(fwidth(spot) * 1.2, vec2(1e-4));
    // Every four bays is a house of its own.
    float house = floor(spot.x / 4.0), own = hash(vec2(house + trait.y * 17.0, seed * 997.0));
    vec3 stone = mix(mix(ink.rgb, hueY.rgb, 0.30 + 0.12 * own), vec3(0.95, 0.90, 0.80), 0.35) * (0.60 + 0.20 * own);
    stone = mix(stone, mix(stone, hueR.rgb, 0.25), step(0.88, own));
    stone = mix(stone, mix(vec3(0.93, 0.89, 0.82), hueY.rgb, 0.10) * (0.84 + 0.14 * own), light);
    // The street lies in the shadow of its houses.
    float open = 0.34 + 0.66 * smoothstep(-4.0, 21.0, y);
    if (trait.y > 7.5 && trait.y < 16.0) open *= 0.6;
    vec3 col = stone, glow = vec3(0.0);
    float shine = 0.0;

    if (part < 0.5) {
        float bay = floor(spot.x), fx = fract(spot.x), base = step(y, 4.2);
        float fl = base > 0.5 ? 0.0 : floor((y - 4.2) / 3.2) + 1.0, fy = base > 0.5 ? y / 4.2 : fract((y - 4.2) / 3.2), wy = base > 0.5 ? w.y / 4.2 : w.y / 3.2;
        float detail = 1.0 - smoothstep(0.25, 0.7, w.x);
        float wide = base > 0.5 ? 0.36 : 0.21, lo = base > 0.5 ? 0.05 : 0.10, hi = base > 0.5 ? 0.80 : 0.80;
        float frame = in_(fx, 0.5 - wide - 0.075, 0.5 + wide + 0.075, w.x) * in_(fy, lo - 0.06, hi + 0.07, wy);
        float pane = in_(fx, 0.5 - wide, 0.5 + wide, w.x) * in_(fy, lo, hi, wy);
        // Courses of stone, a line under every floor, the seam between houses.
        float course = in_(fract(y / 0.62), 0.0, 0.07, w.y / 0.62) * mix(0.35, 1.0, base);
        col *= 1.0 - 0.28 * course * detail;
        col *= 1.0 - 0.30 * in_(fy, 0.0, 0.035, wy) * detail;
        col *= 1.0 - 0.35 * in_(abs(fract(spot.x / 4.0 + 0.5) - 0.5) * 4.0, -1.0, 0.03, w.x) * detail;
        // Trims catch the light; the window is set back under a shadow.
        col = mix(col, stone * 1.18, (frame - pane) * detail);
        col *= 1.0 - 0.40 * in_(fy, hi + 0.07, hi + 0.12, wy) * in_(fx, 0.5 - wide - 0.1, 0.5 + wide + 0.1, w.x) * detail;
        float id = hash(vec2(bay + trait.y * 41.0, fl * 7.0 + floor(seed * 4096.0)));
        float on = step(mix(0.70, 0.93, light) - 0.18 * energy, id);
        vec3 refl = heaven(reflect(-toEye, n)) * mix(0.42, 0.75, light);
        vec3 glass = mix(sky.rgb * 0.20, refl, 0.55);
        float room = 0.55 + 0.45 * smoothstep(lo, hi, fy);
        vec3 lamp = mix(hueY.rgb, hueR.rgb, 0.10 + 0.28 * fract(id * 37.0)) * room * 1.25;
        // Curtains to the sides.
        float cloth = smoothstep(0.35, 1.0, abs(fx - 0.5) / wide);
        glass = mix(glass, stone * 0.55, cloth * 0.4 * step(fract(id * 13.0), 0.6));
        float bars = max(in_(abs(fx - 0.5), -1.0, 0.018, w.x), in_(fy, 0.60, 0.625, wy)) * detail;
        glass = mix(glass, stone * 0.85, bars);
        if (base > 0.5) {
            // Shops, with their awnings.
            float shop = hash(vec2(house, trait.y + seed * 311.0));
            vec3 cloth_ = shop < 0.3 ? hueR.rgb : shop < 0.55 ? hueG.rgb : shop < 0.75 ? hueA.rgb : ink.rgb * 0.4;
            float awn = in_(fy, 0.62, 0.84, wy) * in_(fx, 0.06, 0.94, w.x) * step(fract(shop * 9.0), 0.6);
            on = max(on, step(0.35, shop));
            glass = mix(glass, cloth_ * (0.55 + 0.25 * step(0.5, fract(fx * 6.0))), 0.0);
            col = mix(col, glass, pane);
            col = mix(col, cloth_ * 0.7 * (0.7 + 0.3 * step(0.5, fract(fx * 5.0))), awn);
            pane *= 1.0 - awn;
        } else {
            // Shutters on some houses, a railing before every window.
            float shut = step(0.55, fract(own * 5.0)) * in_(abs(fx - 0.5), wide + 0.02, wide + 0.17, w.x) * in_(fy, lo, hi, wy);
            vec3 paint = mix(hueA.rgb, hueG.rgb, fract(own * 23.0)) * 0.5 + 0.15;
            col = mix(col, paint * (0.75 + 0.25 * step(0.5, fract(fy * 16.0)) * detail), shut * 0.85);
            col = mix(col, glass, pane);
            float iron = max(step(0.55, fract(fx * 26.0)) * detail + 0.45 * (1.0 - detail), in_(fy, 0.36, 0.385, wy)) * in_(fy, lo, 0.385, wy) * in_(fx, 0.5 - wide - 0.02, 0.5 + wide + 0.02, w.x);
            col *= 1.0 - 0.75 * iron;
            pane *= 1.0 - 0.75 * iron;
        }
        glow = lamp * pane * on * (1.0 - bars * 0.8) * (0.8 + 0.6 * kick) * mix(1.0, 0.35, light);
        if (y < 0.0) { col = stone * 0.4; glow = vec3(0.0); }
    } else if (part < 1.5) {
        // Slate, in rows.
        float row = fract(y / 0.42), off = fract(spot.x * 5.0 + 0.5 * mod(floor(y / 0.42), 2.0));
        float fine = 1.0 - smoothstep(0.08, 0.3, w.y);
        col = mix(mix(sky.rgb, hueA.rgb, 0.22) * 0.55 + 0.10, vec3(0.44, 0.49, 0.56), light) * (0.85 + 0.25 * own);
        col *= 1.0 - fine * (0.35 * step(row, 0.14) + 0.18 * step(off, 0.09));
        shine = 0.25;
        open = 1.0;
    } else if (part < 2.5) {
        // Zinc sheets with standing seams.
        float seam = in_(fract(spot.x * 1.6), 0.0, 0.08, w.x * 1.6);
        float stain = hash(vec2(floor(spot.x * 1.6), floor(y * 0.7) + trait.y));
        col = mix(mix(ink.rgb, hueA.rgb, 0.45) * 0.42, vec3(0.66, 0.70, 0.74), light) * (0.78 + 0.35 * stain) * (1.0 - 0.4 * seam);
        shine = 0.5;
        open = 1.0;
    } else if (part < 3.5) {
        col = mix(mix(ink.rgb, hueA.rgb, 0.3) * 0.40, vec3(0.62, 0.66, 0.70), light);
        if (spot.x < 5.0) {
            float pane = in_(spot.x, 0.22, 0.78, w.x) * in_(spot.y, 0.12, 0.80, w.y);
            float bar = in_(abs(spot.x - 0.5), -1.0, 0.03, w.x);
            col = mix(stone, mix(sky.rgb * 0.2, heaven(reflect(-toEye, n)) * 0.5, 0.5), pane * (1.0 - bar));
            glow = hueY.rgb * pane * (1.0 - bar) * step(0.60, hash(vec2(trait.y * 5.0 + floor(world.x / 6.0), seed * 511.0))) * mix(0.9, 0.2, light);
        }
        open = 1.0;
    } else if (part < 4.5) {
        // Wrought iron: bars between two rails, with a scroll in every other one.
        float fx = fract(spot.x * 9.0), d = 1.0 - smoothstep(0.1, 0.45, w.x * 9.0);
        float bar = in_(abs(fx - 0.5), -1.0, 0.10, w.x * 9.0), rail = in_(y, 0.92, 1.1, w.y) + in_(y, 0.02, 0.10, w.y);
        vec2 q = vec2(fract(spot.x * 4.5) - 0.5, (y - 0.5) * 0.75);
        float curl = in_(abs(length(q) - 0.25), -1.0, 0.05, w.x * 4.5);
        float solid = max(rail, max(bar, curl) * d);
        if (solid < 0.5) discard;
        col = mix(sky.rgb * 0.35, vec3(0.12, 0.13, 0.15), light);
    } else if (part < 5.5) {
        col = stone * 1.10;
        open = max(open, 0.6);
    } else {
        col = mix(stone, hueR.rgb, 0.22) * 0.8;
        open = 1.0;
    }

    // The houses across the street keep the sun from the lower floors.
    float edge = 9.5 + 5.0 * hash(vec2(floor(spot.x / 4.0 + 0.37) + trait.y * 3.0, seed * 613.0)) - 7.0 * smoothstep(0.30, 0.5, abs(fract(spot.x / 15.0) - 0.5));
    float sunny = part > 0.5 && part < 3.5 ? 1.0 : smoothstep(edge - 0.35, edge + 0.35, y);
    if (part > 5.5) sunny = 1.0;
    if (part > 3.5 && part < 4.5) sunny = 0.3;
    // Under the ledges it is dark.
    if (part > 4.5 && part < 5.5 && (y < 7.352 || (y > 16.94 && y < 16.952) || (y > 20.19 && y < 20.301))) { sunny = 0.0; open = 0.22; }
    vec3 c = lit(col, n, open, sunny);
    c += heaven(reflect(-toEye, n)) * shine * pow(1.0 - max(dot(n, toEye), 0.0), 3.0) * 0.7;
    // The mark's own roofs shine, so that it is read from the other city.
    if (mark_ > 0.5 && part > 0.5 && part < 2.5) {
        float ridge = part > 1.5 ? 1.0 : smoothstep(20.0, 25.0, y);
        vec3 gold = mix(hueB.rgb, dusk(), 0.15);
        float sheet = 0.72 + 0.28 * hash(vec2(floor(spot.x * 1.6), floor(y * 0.7) + trait.y));
        c = mix(c, gold * sheet * (0.40 + 0.75 * max(dot(n, SUN), 0.0) + 0.7 * kick), 0.85 * ridge);
        glow += gold * ridge * sheet * mix(0.30, 0.0, light);
    }
    FRAGCOLOR = vec4(aired(c, world) + glow * exp(-distance(world, CAMERA_POSITION) * 0.0012), 1.0);
}
