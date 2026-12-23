VARYING vec3 dir;
const float LAP = 6283.1853;    // scene.loop: `time` starts over here
// Noise does not come round like a wave does, so MAIN paints the last seconds of a lap twice and blends.
float now;

// The big sign: its middle, and the size of one cell of the mark.
const vec2 SIGN = vec2(0.0, 44.0);
const float CELL = 1.62;
const vec2 SMALL = vec2(-57.0, 14.5);
const float SMALL_CELL = 0.98;

// Whole numbers: a hash made of sines differs from pixel to pixel on Apple GPUs.
uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash(vec2 p) { ivec2 i = ivec2(floor(p * 64.0 + 0.5)); return float(scramble(uint(i.x) + scramble(uint(i.y) + 0x3c6ef372u)) >> 8) / 16777216.0; }
float noise(vec2 p)
{
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(i), hash(i + vec2(1, 0)), f.x), mix(hash(i + vec2(0, 1)), hash(i + vec2(1, 1)), f.x), f.y);
}

// How bright the letter over this column burns.
float tube(float column)
{
    return column < 10.0 ? tubesA.x : column < 26.0 ? tubesA.y : column < 37.0 ? tubesA.z : column < 48.0 ? tubesA.w
         : column < 60.0 ? tubesB.x : column < 71.0 ? tubesB.y : tubesB.z;
}
// The same for the light it throws, which has no edges.
float shine(float x)
{
    float v = mix(tubesA.x, tubesA.y, smoothstep(5.0, 15.0, x));
    v = mix(v, tubesA.z, smoothstep(21.0, 31.0, x));
    v = mix(v, tubesA.w, smoothstep(32.0, 42.0, x));
    v = mix(v, tubesB.x, smoothstep(43.0, 54.0, x));
    v = mix(v, tubesB.y, smoothstep(55.0, 65.0, x));
    return mix(v, tubesB.z, smoothstep(66.0, 76.0, x));
}
vec3 letterHue(float column)
{
    float t = clamp(column / 81.0, 0.0, 1.0);
    return mix(mix(hueB.rgb, hueA.rgb, smoothstep(0.05, 0.55, t)), hueC.rgb, smoothstep(0.55, 0.95, t));
}

// How much of a point is tube, and its color, for light themes: there the sign
// is paint, which has to show whatever its brightness.
float cover;
vec3 paintOf;

// Neon at a point of the wall: rgb is the light of the tubes themselves, and
// `spill` what they throw on the bricks around them.
vec3 neon(vec2 p, float blur, out vec3 spill)
{
    vec3 c = vec3(0.0);
    vec2 q = (p - SIGN) / CELL;
    float column = q.x + 40.5;
    vec3 hue = letterHue(column);
    float on = tube(column);
    vec2 uv = q / vec2(91.0, 29.0) + 0.5;
    vec2 cl = clamp(uv, 0.0, 1.0);
    float out_ = length((uv - cl) * vec2(91.0, 29.0));
    float d = (texture(name, cl).r - 0.5) * 8.0 + out_;
    // The tubes run inside the outline of every letter.
    float line = abs(d + 0.62);
    float core = smoothstep(0.19 + blur, 0.06, line);
    float glass = smoothstep(0.34 + blur, 0.16, line);
    c += mix(hue * 1.15, hue * 0.85 + 0.34, core) * glass * on;
    c += hue * exp(-line * 2.6) * 0.22 * on;
    cover = glass * mix(0.25, 1.0, min(on, 1.0));
    paintOf = hue;
    float wide = textureLod(halo, cl, 2.0).b * exp(-out_ * 0.13);
    spill = hue * (wide * 1.05 + 0.40 * exp(-length(max(abs(q) - vec2(38.0, 7.0), 0.0)) * 0.085)) * mix(shine(column), 1.0, 0.12);

    // The small sign by the door.
    vec2 s = (p - SMALL) / SMALL_CELL;
    vec2 su = s / 25.0 + 0.5, sc = clamp(su, 0.0, 1.0);
    float so = length((su - sc) * 25.0);
    float sd = abs((texture(icon, sc).r - 0.5) * 8.0 + 0.42 + so);
    float so_n = tubesB.w;
    c += mix(hueD.rgb * 1.1, hueD.rgb * 0.85 + 0.25, smoothstep(0.2 + blur, 0.05, sd)) * smoothstep(0.38 + blur, 0.18, sd) * so_n;
    c += hueD.rgb * exp(-sd * 2.6) * 0.16 * so_n;
    float small = smoothstep(0.38 + blur, 0.18, sd);
    paintOf = mix(paintOf, hueD.rgb, small);
    cover = max(cover, small * mix(0.25, 1.0, min(so_n, 1.0)));
    spill += hueD.rgb * (textureLod(iconHalo, sc, 2.0).b * exp(-so * 0.2) * 0.75 + 0.16 * exp(-length(s) * 0.09)) * so_n;
    return c;
}

// The wall and all that hangs on it. `mirror` leaves out what a puddle hides.
vec3 wall(vec2 p, vec3 v, float far, bool mirror)
{
    float blur = clamp((abs(dFdx(p.x)) + abs(dFdy(p.y))) * 0.4, 0.0, 1.0);
    if (mirror) blur = 0.35;
    vec3 spill;
    vec3 lamps = neon(p, blur, spill);

    // Bricks, 4 by 1.5 and laid in a running bond.
    vec2 b = vec2(p.x / 4.0, p.y / 1.5);
    b.x += mod(floor(b.y), 2.0) * 0.5;
    vec2 id = floor(b), f = fract(b);
    vec2 e = min(f, 1.0 - f) * vec2(4.0, 1.5);
    float sharp = mirror ? 0.0 : 1.0 - smoothstep(0.10, 0.5, blur);
    float joint = mix(0.88, smoothstep(0.06, 0.18, min(e.x, e.y)), sharp);
    float grain = mirror ? 0.5 : noise(p * 2.3) * 0.6 + noise(p * 7.0) * 0.4;
    float tone = 0.62 + 0.5 * hash(id) * sharp + 0.3 * (grain - 0.5);
    vec3 brick = mix(mix(sky.rgb, hueE.rgb, 0.10), ink.rgb, 0.07) + 0.012;
    vec3 clay = mix(mix(sky.rgb, hueE.rgb, 0.14), ink.rgb, 0.10);
    vec3 base = mix(brick, clay, light) * tone * mix(0.45, 1.0, joint);

    // A roller door under the sign and a lit doorway beside it.
    vec2 g = abs(p - vec2(8.0, 11.5)) - vec2(27.0, 11.5);
    float gate = max(g.x, g.y);
    if (gate < 0.0) {
        float slat = 0.55 + 0.45 * sin(p.y * 4.2);
        base = mix(sky.rgb * 0.9 + ink.rgb * 0.05, mix(sky.rgb, ink.rgb, 0.18), light) * mix(0.7, 0.55 + 0.6 * slat, max(sharp, 0.4));
        // The mark, sprayed on it.
        vec2 gu = (p - vec2(8.0, 11.6)) / (0.95 * 25.0) + 0.5;
        if (all(greaterThan(gu, vec2(0.0))) && all(lessThan(gu, vec2(1.0)))) {
            float paint = smoothstep(0.52, 0.48, texture(icon, gu).r + (grain - 0.5) * 0.05);
            base = mix(base, mix(hueA.rgb * 0.55, hueA.rgb * 0.9, light), paint * 0.75);
        }
    } else if (gate < 0.9) base *= 0.35;
    vec2 w = abs(p - vec2(50.0, 10.5)) - vec2(6.5, 10.5);
    float door = max(w.x, w.y);
    vec3 warm = mix(hueD.rgb, ink.rgb, 0.25);
    vec3 own = vec3(0.0);
    if (door < 0.0) {
        vec2 pane = abs(fract(vec2((p.x - 43.5) / 6.5, p.y / 7.0)) - 0.5);
        float bar = smoothstep(0.44, 0.47, max(pane.x, pane.y));
        own = warm * (0.75 + 0.25 * noise(p * 0.5 + now * 0.2)) * (1.0 - bar) * mix(1.15, 0.6, light) * (1.0 + kick * 0.7);
        base = sky.rgb * 0.2;
    } else if (door < 0.8) base *= 0.4;
    spill += warm * (0.55 + kick * 0.5) * exp(-max(door, 0.0) * 0.22);

    // Drain pipes and cables.
    float pipe = min(abs(p.x + 74.0), abs(p.x - 72.0));
    if (pipe < 1.1) base = mix(sky.rgb, ink.rgb, mix(0.10, 0.45, light)) * (0.35 + 1.1 * sqrt(max(0.0, 1.0 - pipe * pipe / 1.21)));
    float cable = abs(p.y - (57.0 + 0.0011 * (p.x - 5.0) * (p.x - 5.0)));
    base *= 1.0 - 0.8 * smoothstep(0.35, 0.15, cable);
    base *= 1.0 - 0.6 * smoothstep(0.4, 0.2, abs(p.x - 34.0)) * step(56.0, p.y);

    // Lit by the tubes, the lamp in hand, the sky and passing cars.
    float t = distance(p, touch.xy);
    vec3 lit = spill * mix(2.6, 1.0, light) + mix(vec3(0.30), vec3(0.95), light) + (hueC.rgb * 0.5 + 0.5) * flash * 2.4;
    lit += mix(ink.rgb, hueD.rgb, 0.3) * touching * exp(-t * t * 0.0024) * 1.7;
    if (car >= 0.0) {
        float x = mix(-190.0, 190.0, car);
        lit += ink.rgb * exp(-(p.x - x) * (p.x - x) * 0.001225) * exp(-abs(p.y - 12.0) * 0.045) * 1.5;
    }
    // Water running down the bricks.
    float wet = mirror ? 0.0 : pow(noise(vec2(p.x * 1.6, p.y * 0.10 + now * 0.9)), 5.0) * rain;
    vec3 col = base * lit * mix(1.6, 1.0, light) + spill * (wet * 0.8 + 0.05 * joint) + own;
    col += lamps * mix(1.0, 0.0, light);
    col = mix(col, paintOf, cover * light);
    // Over the roof there is only sky.
    float top = smoothstep(74.0, 74.6, p.y);
    vec3 night = mix(sky.rgb * 0.45 + hueA.rgb * 0.05, mix(sky.rgb, vec3(1.0), 0.4), light) + flash * 0.5 * (1.0 - light);
    col = mix(col * (1.0 - 0.5 * smoothstep(0.9, 0.3, abs(p.y - 73.4))), night, top);
    return mix(col, night, smoothstep(140.0, 420.0, far));
}

vec3 paint()
{
    vec3 v = normalize(dir), o = CAMERA_POSITION;
    float toWall = v.z < -1e-4 ? -o.z / v.z : 1e5;
    float toStreet = v.y < -1e-4 ? -o.y / v.y : 1e5;
    vec3 col;
    if (toWall < toStreet) {
        vec3 p = o + v * toWall;
        col = wall(p.xy, v, min(toWall, 1e4), false);
        // The foot of the wall is in its own shade.
        col *= 0.55 + 0.45 * smoothstep(0.0, 7.0, p.y);
    } else {
        vec3 p = o + v * toStreet;
        vec2 a = p.xz;
        // Pavement by the wall, then the street.
        float curb = step(16.0, a.y);
        float puddle = smoothstep(0.40, 0.62, noise(a * 0.055 + 3.0) * 0.7 + noise(a * 0.16) * 0.3 + 0.08 * rain);
        float rough = noise(a * 1.7) * 0.5 + noise(a * 5.1) * 0.5;
        vec2 slope = (vec2(noise(a * 1.3 + now * 0.5), noise(a * 1.3 + 7.0 - now * 0.4)) - 0.5) * mix(0.10, 0.012, puddle);
        // Rings where drops land.
        for (int k = 0; k <= detail; ++k) {
            vec2 g = a / (5.0 + float(k) * 2.3) + float(k) * 3.7;
            vec2 id = floor(g);
            float beat = now * (1.1 + 0.3 * float(k)) + hash(id) * 9.0, turn = floor(beat), age = fract(beat);
            if (hash(id + turn * 0.37) > rain) continue;
            vec2 c = fract(g) - 0.3 - 0.4 * vec2(hash(id + turn), hash(id - turn));
            float r = length(c), w = sin((r - age * 0.42) * 62.0) * exp(-(r - age * 0.42) * (r - age * 0.42) * 225.0) * (1.0 - age);
            slope += c / max(r, 0.01) * w * (0.10 + kick * 0.10) * mix(0.4, 1.0, puddle);
        }
        vec3 n = normalize(vec3(slope.x, 1.0, slope.y));
        vec3 r = reflect(v, n);
        float fres = mix(0.30, 0.62, puddle) + 0.38 * pow(1.0 - max(-v.y, 0.0), 3.0);
        vec3 seen;
        if (r.z < -0.01) {
            float reach = -a.y / r.z;
            // Twice as low as a mirror would show it, or the sign would be out of the picture.
            vec2 q = vec2(p.x + r.x * reach, r.y * reach * 1.9);
            seen = wall(q, r, toStreet + reach, true);
            if (detail > 0) {
                // Wet asphalt smears a light toward whoever looks at it.
                float smear = mix(9.0, 2.2, puddle);
                seen = seen * 0.4 + 0.3 * wall(q + vec2(0.4, smear), r, toStreet + reach, true)
                                  + 0.3 * wall(q - vec2(0.4, smear), r, toStreet + reach, true);
            }
        } else seen = mix(sky.rgb * 0.45, mix(sky.rgb, vec3(1.0), 0.3), light);
        vec3 tar = mix(mix(sky.rgb * 0.45, ink.rgb, 0.03), mix(sky.rgb, ink.rgb, 0.22), light) * (0.7 + 0.5 * rough);
        tar = mix(tar, tar * 1.35, 1.0 - curb);
        float seam = smoothstep(0.35, 0.12, abs(a.y - 16.0));
        tar *= 1.0 - 0.6 * seam;
        if (curb < 0.5) tar *= 0.75 + 0.25 * smoothstep(0.02, 0.05, min(abs(fract(a.x / 11.0) - 0.5), abs(fract(a.y / 8.0) - 0.5)) );
        vec3 spill;
        vec3 unused = neon(vec2(a.x, 30.0), 0.4, spill);
        tar += tar * spill * 3.0 * exp(-a.y * 0.018) + tar * flash * 2.0;
        col = mix(tar, seen, fres * mix(1.0, 0.55, light));
        vec3 haze = mix(sky.rgb * 0.45 + hueA.rgb * 0.05, mix(sky.rgb, vec3(1.0), 0.4), light);
        col = mix(col, haze, smoothstep(140.0, 420.0, toStreet));
    }
    // Rain hangs in the air and takes the sign's color.
    vec2 m = v.xy + vec2(0.0, -0.18);
    vec3 mist = mix(mix(hueB.rgb, hueA.rgb, smoothstep(-0.4, 0.0, v.x)), hueC.rgb, smoothstep(0.0, 0.5, v.x));
    float mean = (tubesA.x + tubesA.y + tubesA.z + tubesA.w + tubesB.x + tubesB.y + tubesB.z) / 7.0;
    col += mist * exp(-dot(m, m) * 5.5) * 0.10 * (0.4 + rain) * mean * (1.0 - light);
    return col;
}

void MAIN()
{
    now = time;
    vec3 col = paint();
    if (time > LAP - 6.0) {
        now = time - LAP;
        col = mix(col, paint(), smoothstep(LAP - 6.0, LAP, time));
    }
    FRAGCOLOR = vec4(col, 1.0);
}
