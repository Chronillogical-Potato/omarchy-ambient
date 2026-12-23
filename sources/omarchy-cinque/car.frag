VARYING vec3 world;
VARYING vec3 turned;
VARYING vec2 spot;
VARYING vec2 kind;
VARYING vec3 own;

// Whole numbers all the way: with sines two neighbours may not agree on a corner.
uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash(float n) { return float(scramble(uint(int(floor(n * 256.0 + 0.5))) + 0x9e3779b9u) >> 8) / 16777216.0; }
float hash2(vec2 p) { ivec2 i = ivec2(floor(p * 64.0 + 0.5)); return float(scramble(uint(i.x) + scramble(uint(i.y) + 0x3c6ef372u)) >> 8) / 16777216.0; }
float noise(vec2 p)
{
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash2(i), hash2(i + vec2(1, 0)), f.x), mix(hash2(i + vec2(0, 1)), hash2(i + vec2(1, 1)), f.x), f.y);
}

// How loud the music is at t, from its lowest band (0) to its highest (1).
float heard(float t)
{
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i / 4][i % 4], spectrum[j / 4][j % 4], b - float(i));
}

// The hour: a bright afternoon on light themes, the last of dusk on dark ones.
vec3 heaven(vec3 d)
{
    float up = clamp(d.y, 0.0, 1.0), near = pow(max(dot(normalize(vec3(d.x, 0.0, d.z)), normalize(vec3(sun.x, 0.0, sun.z))), 0.0), 2.0);
    vec3 rose = mix(hueB.rgb, hueD.rgb, 0.42);
    vec3 dusk = mix(sky.rgb * 0.75 + hueA.rgb * 0.16, sky.rgb * 0.75 + hueA.rgb * 0.05, sqrt(up));
    dusk = mix(dusk, rose * 0.72, exp(-up * 4.2) * (0.42 + 0.38 * near));
    vec3 day = mix(mix(sky.rgb, vec3(1.0, 0.95, 0.87), 0.55), mix(sky.rgb, mix(hueC.rgb, hueA.rgb, 0.4), 0.46), sqrt(up));
    return mix(dusk, day, light);
}
// The woods along the shore, seen from up here.
vec3 shore() { return mix(mix(sky.rgb * 0.55, mix(hueE.rgb, vec3(0.10, 0.22, 0.14), 0.6), 0.20) * 0.80, mix(mix(hueE.rgb, vec3(0.20, 0.36, 0.16), 0.55), hueA.rgb, 0.18) * 0.52, light); }
vec3 sunshine() { return mix(mix(mix(hueB.rgb, hueD.rgb, 0.55), vec3(1.0), 0.35) * 0.62, vec3(1.42, 1.22, 0.96), light); }
vec3 shade(vec3 n)
{
    vec3 night = mix(sky.rgb * 0.9 + hueA.rgb * 0.20 + ink.rgb * 0.10, sky.rgb * 0.5 + mix(hueB.rgb, hueD.rgb, 0.5) * 0.12, 0.5 - 0.5 * n.y);
    vec3 day = mix(vec3(0.42, 0.47, 0.57), vec3(0.37, 0.32, 0.27), 0.5 - 0.5 * n.y);
    return mix(night, day, light);
}
// The two lanterns and the gate they hang by.
vec3 flame() { return mix(hueD.rgb, vec3(1.0, 0.86, 0.62), 0.45); }
vec3 lanterns(vec3 p, vec3 n)
{
    vec3 sum = vec3(0.0);
    vec3 at[3] = vec3[3](vec3(-2.75, 2.0, -7.9), vec3(1.35, 2.0, -7.9), vec3(-0.7, 1.3, -7.6));
    for (int i = 0; i < 3; ++i) {
        vec3 way = at[i] - p;
        float d2 = dot(way, way);
        sum += flame() * (0.35 + 0.65 * max(dot(n, way / sqrt(d2 + 0.01)), 0.0)) * (i == 2 ? 1.5 : 1.0) / (0.5 + d2 * 0.62);
    }
    return sum * mix(1.35 + 0.8 * bass, 0.10, light);
}
vec3 lit(vec3 albedo, vec3 p, vec3 n, float reach) { return albedo * (sunshine() * max(dot(n, sun), 0.0) * reach + shade(n) + lanterns(p, n)); }

// What the lacquer mirrors: the sky, the house along one side with the trees in
// bloom before it, and the stones below.
vec3 around(vec3 d, float rough)
{
    float soft = 0.02 + rough * 0.4;
    vec3 c = heaven(vec3(d.x, max(d.y, 0.0), d.z));
    float a = atan(d.x, -d.z), house = smoothstep(1.5, 1.2, abs(a + 0.15));
    vec3 white = mix(ink.rgb, vec3(1.0), 0.4) * mix(0.30, 0.66, light), roof = mix(hueF.rgb, hueD.rgb, 0.35) * mix(0.20, 0.42, light);
    float top = 0.30 + 0.12 * smoothstep(0.5, 0.45, abs(a + 0.1)) + 0.05 * sin(a * 3.0);
    c = mix(c, roof, house * smoothstep(top + soft, top - soft, d.y));
    c = mix(c, white + flame() * (1.0 - light) * 0.8 * smoothstep(0.35, 0.0, abs(a + 0.05)), house * smoothstep(top * 0.62 + soft, top * 0.62 - soft, d.y));
    float crown = noise(vec2(a * 5.0, d.y * 7.0)) + 0.5 * noise(vec2(a * 13.0, d.y * 17.0));
    c = mix(c, mix(hueB.rgb, hueF.rgb, 0.3) * mix(0.55, 0.95, light), smoothstep(0.72, 0.92 + rough, crown) * smoothstep(0.05, 0.18, d.y) * smoothstep(0.72, 0.35, d.y) * mix(0.75, 0.5, light));
    vec3 ground = mix(mix(ink.rgb, hueD.rgb, 0.25) * mix(0.10, 0.52, light), sky.rgb * 0.35, 0.3) * (0.8 + 0.4 * noise(d.xz / max(0.08, -d.y) * 3.0));
    return mix(ground, c, smoothstep(-soft, soft, d.y));
}
float line(float d, float wide) { float a = fwidth(d) + 1e-5; return 1.0 - smoothstep(wide, wide + a * 1.5, abs(d)); }
float inside(float d) { return 1.0 - smoothstep(-0.5, 0.5, d / (fwidth(d) + 1e-5)); }
// Twill: two by two, over and under.
float weave(vec2 p)
{
    vec2 q = p * 130.0;
    float d = fract((floor(q.x) + floor(q.y)) * 0.25) < 0.5 ? 1.0 : 0.0;
    float fine = 1.0 - smoothstep(0.35, 1.1, max(fwidth(q.x), fwidth(q.y)));
    return mix(0.5, d, fine);
}
const float BLACK = 0.0;

SHARED_VARS { float reach; };
void DIRECTIONAL_LIGHT() { SHARED.reach = SHADOW_CONTRIB; }
void AMBIENT_LIGHT() {}
void SPECULAR_LIGHT() {}

// How far a place (side given as z > 0) is out of the nearest lamp tube, and out of the web between the three.
vec2 pods(vec3 p)
{
    vec3 d = normalize(vec3(0.971, -0.198, -0.132)), a = p - vec3(1.935, 0.592, 0.797), b = p - vec3(1.980, 0.567, 0.625), c = p - vec3(2.075, 0.488, 0.709);
    float u = length(a - d * dot(a, d)) - 0.070, v = length(b - d * dot(b, d)) - 0.070, w = length(c - d * dot(c, d)) - 0.043;
    float k = 0.030, h = clamp(0.5 + 0.5 * (v - u) / k, 0.0, 1.0), m = mix(v, u, h) - k * h * (1.0 - h);
    h = clamp(0.5 + 0.5 * (w - m) / k, 0.0, 1.0);
    return vec2(min(min(u, v), w), mix(w, m, h) - k * h * (1.0 - h));
}
void MAIN()
{
    SHARED.reach = 1.0;
    if (body > 0.5) {
        vec3 p = own;
        float side = abs(p.z);
        // The arches, and the cockpit with its open top.
        if (length(p.xy - vec2(1.365, 0.335)) < 0.372 && side > 0.80) discard;
        if (length(p.xy - vec2(-1.365, 0.355)) < 0.398 && side > 0.80) discard;
        // The tubes of the lamps go through the wing, and the tail has a face of its own.
        if (p.x > 1.6 && pods(vec3(p.xy, side)).x < -0.0015) discard;
        if (p.x < -1.86 && side < 0.846 && p.y < 0.748 - 0.046 * pow(max(0.0, (side - 0.808) / 0.050), 2.4)) discard;
        float bow = side / 0.648;
        if (p.y > 0.60 && p.x > -0.33 && side < mix(0.505, 0.655, smoothstep(0.50, 1.00, p.x)) && p.x < 1.488 - 0.484 * pow(bow, 2.83)) discard;
    }
    if (int(kind.x + 0.5) == 3) {
        // Seven pairs of thin spokes.
        float r = spot.x / rim, a = spot.y / 6.2832 * 7.0, f = abs(fract(a) - 0.5) / 7.0 * 6.2832 * r;
        float half_ = mix(0.050, 0.105, smoothstep(0.25, 1.0, r)), arm = abs(f - half_);
        if (r > 0.27 && r < 0.925 && arm > mix(0.042, 0.033, r)) discard;
    }
    BASE_COLOR = vec4(1.0);
}
void POST_PROCESS()
{
    vec3 n = turned / max(length(turned), 1e-5), look = normalize(CAMERA_POSITION - world), p = own;
    if (dot(n, look) < 0.0) n = -n;
    int k = int(kind.x + 0.5);
    float reach = SHARED.reach, side = abs(p.z), gloss = 0.0, rough = 0.0, thin = 1.0;
    // The car is what it is under any theme: pearl, bare carbon and one red line.
    vec3 white = vec3(0.84, 0.805, 0.725), base = white, glow = vec3(0.0);
    vec3 red = vec3(0.60, 0.024, 0.016), carbon = vec3(0.009, 0.011, 0.015);

    if (body > 0.5) {
        gloss = 1.0;
        float black = 0.0;
        // The bonnet: narrow at the nose, out to the foot of the screen.
        float hood = mix(mix(0.640 + 0.265 * smoothstep(1.27, 1.06, p.x), 0.585, smoothstep(1.32, 1.72, p.x)), 0.508, smoothstep(1.70, 2.20, p.x));
        // Where the pearl ends over the grille, and comes down ahead of the wheel.
        float brow = 0.272 - 0.120 * smoothstep(0.70, 0.90, side);
        float nose = step(1.75, p.x);
        black = max(black, inside(side - hood) * step(0.98, p.x) * step(0.42, p.y + (p.x - 1.7) * 0.5));
        black = max(black, inside(side - 0.508) * nose * step(p.y, 0.45));
        black = max(black, inside(p.y - brow) * step(1.93, p.x) * step(side, 0.945));
        // The panel between the wheel and the end of the nose.
        float vent = inside(max(max(p.y - 0.292, 0.125 - p.y), p.x - (2.010 + (p.y - 0.18) * 1.15))) * step(1.70, p.x) * step(0.82, side);
        // Around the cockpit and over the engine.
        float shelf = 0.905 - 0.150 * smoothstep(0.20, -0.50, p.x) - 0.150 * smoothstep(-0.42, -1.00, p.x);
        black = max(black, inside(side - shelf) * step(p.x, 1.06) * step(0.62, p.y));
        // The flank under the doors: from the front wheel up to the rear one.
        float hem = 0.352 + 0.066 * smoothstep(0.95, 0.0, p.x) + 0.062 * smoothstep(0.05, -1.0, p.x);
        float low = inside(p.y - hem) * step(-1.02, p.x) * step(p.x, 1.02) * step(0.5, side);
        black = max(black, low);
        // The tail is carbon from lamp to lamp, and under the wings behind the wheels.
        float aft = step(p.x, -1.70), panel = step(p.x, -1.86) * inside(max(p.y - 0.757, side - mix(0.862, 0.812, smoothstep(0.60, 0.75, p.y))));
        black = max(black, max(panel, aft * inside(p.y - 0.597)));
        black = max(black, inside(p.y - 0.125));
        vec2 fibre = panel > 0.5 ? p.zy : low > 0.5 ? p.xy : p.xz + p.yy * vec2(0.7, 0.2);
        base = mix(base, carbon * (0.75 + 0.5 * weave(fibre)), black);
        base = mix(base, carbon * 1.6, vent);
        gloss = mix(1.0, mix(0.50, 0.13, light), black * (1.0 - low));
        gloss = mix(gloss, mix(0.55, 0.36, light), max(low, vent));
        // The hollow in the flank, with a lit edge where the skin turns in.
        float roofed = p.y - (0.400 + (p.x - 0.04) * 0.34 - 0.10 * smoothstep(-0.35, -0.75, p.x) * 0.3), front = p.x - (0.085 + 0.12 * (0.30 - p.y));
        float hollow = low * inside(max(roofed, front)) * step(0.175, p.y);
        gloss *= 1.0 - 0.92 * hollow;
        base *= 1.0 - 0.80 * hollow;
        // The blade ahead of it, turned up to the light, and the panel over it, rolling in.
        float blade = low * step(0.0, front) * inside(p.y - (0.225 + 0.075 * smoothstep(0.10, 0.80, p.x)));
        gloss *= 1.0 + 0.9 * low * exp(-max(roofed, 0.0) * 32.0) * step(0.0, roofed) * step(front, 0.0);
        glow += white * mix(0.012, 0.034, light) * (blade * smoothstep(0.90, 0.10, p.x) * smoothstep(0.14, 0.23, p.y) + 1.4 * low * line(front, 0.010) * step(roofed, 0.0) * step(0.175, p.y));
        glow += white * mix(0.010, 0.030, light) * low * step(p.y, 0.170) * step(0.140, p.y);
        // The one stripe, from the badge over the crease and under the nose.
        float wide_ = 0.040 + 0.012 * smoothstep(1.9, 2.35, p.x);
        float stripe = max(inside(side - wide_) * step(1.86, p.x) * step(0.135, p.y), inside(side - 0.040) * step(p.x, -1.25) * step(0.74, p.y));
        base = mix(base, red, stripe);
        gloss = mix(gloss, mix(0.6, 0.20, light), stripe);
        glow += red * stripe * heard((2.4 - p.x) * 1.9) * mix(0.9, 0.20, light);
        // Under the crease it is in the shade, and two folds run up the bonnet from there.
        base *= 1.0 - 0.55 * stripe * inside(p.y - 0.285);
        glow += white * mix(0.008, 0.030, light) * line(side - 0.066 - (2.335 - p.x) * 0.60, 0.011) * smoothstep(1.98, 2.28, p.x) * step(0.31, p.y);
        // The drop the badge lies in.
        float drop = length(vec2(p.x - 1.775, side * mix(1.0, 1.7, smoothstep(1.76, 1.90, p.x)))) - 0.100;
        base = mix(base, vec3(0.008), line(drop, 0.004) * step(1.6, p.x));
        // A black rim around the tubes of the lamps, and the web that joins them.
        vec2 pod = pods(vec3(p.xy, side));
        float rim_ = inside(min(pod.x - 0.005, pod.y)) * step(1.6, p.x);
        base = mix(base, vec3(0.010), rim_);
        gloss = mix(gloss, 0.35, rim_);
        // The grille.
        float mouth = black * step(2.0, p.x) * inside(p.y - min(brow, 0.262)) * step(0.052, side) * step(0.120, p.y);
        vec2 mesh = abs(fract(vec2(p.z + p.y, p.z - p.y) * 40.0) - 0.5);
        float hole = mouth;
        base = mix(base, carbon * 0.8 * smoothstep(0.34, 0.46, max(mesh.x, mesh.y)), hole);
        gloss *= 1.0 - 0.9 * hole;
        // The inlet in the shelf by the engine.
        vec2 g = vec2(max(abs(p.x + 0.66) - 0.085, 0.0), max(abs(side - shelf + 0.105) - 0.035, 0.0));
        float inlet = inside(length(g) - 0.018) * step(0.7, p.y);
        base *= 1.0 - inlet; gloss *= 1.0 - inlet;
        // Louvres in the collar by the mirrors.
        float slat = inside(max(abs(p.x - 1.05) - 0.075, abs(side - 0.80) - 0.060)) * step(0.7, p.y) * step(0.5, fract(p.x * 42.0));
        base *= 1.0 - 0.9 * slat; gloss *= 1.0 - slat;
        // Seams: the door, the post ahead of the rear wheel, the lid.
        float seam = 0.0;
        seam = max(seam, line(p.x + 0.025, 0.0028) * step(hem, p.y) * step(shelf, side));
        seam = max(seam, line(p.x + 0.885, 0.0028) * low);
        seam = max(seam, line(p.x - 0.985 + 0.10 * max(p.y - 0.55, 0.0), 0.0025) * step(0.80, side) * step(p.y, 0.76));
        seam = max(seam, line(p.y - hem, 0.0035) * step(-1.02, p.x) * step(p.x, 1.02) * step(0.8, side));
        seam = max(seam, line(side - hood, 0.0035) * step(1.02, p.x) * step(0.42, p.y + (p.x - 1.7) * 0.5));
        seam = max(seam, inside(length(p.xy - vec2(-0.085, 0.735)) - 0.010) * step(0.8, side));
        base *= 1.0 - 0.85 * seam;
        gloss *= 1.0 - seam;
        // Its name, small, behind the door.
        vec2 name = vec2((p.z > 0.0 ? p.x + 1.03 : -0.85 - p.x) / 0.18, (p.y - 0.500) / 0.045);
        if (all(greaterThan(name, vec2(0.0))) && all(lessThan(name, vec2(1.0))) && side > 0.8)
            base = mix(base, vec3(0.03), texture(marks, vec2(name.x, 1.0 - name.y)).a * 0.85);
        // The lips of the arches.
        float lip = min(length(p.xy - vec2(1.365, 0.335)) - 0.372, length(p.xy - vec2(-1.365, 0.355)) - 0.398);
        if (side > 0.80) base *= mix(0.30, 1.0, smoothstep(0.003, 0.010, lip));
        thin = 0.50 + 0.50 * smoothstep(0.10, 0.42, p.y);
        // Its inner side, seen through the cockpit.
        if (dot(turned, look) > 0.0) { base = vec3(0.012); gloss = 0.0; glow = vec3(0.0); }
    } else if (k == 1) {
        base = carbon * (0.65 + 0.7 * weave(p.xz + p.yy * vec2(0.7, 0.2))); gloss = mix(0.16, 0.30, light) * smoothstep(0.05, 0.60, p.y); thin = 0.40 + 0.60 * smoothstep(0.10, 0.50, p.y);
        // The stripe goes on over the engine.
        float tail_ = inside(side - 0.040) * step(p.x, -1.25) * step(-1.90, p.x) * step(0.795, p.y) * step(p.y, 0.960 + 0.12 * step(-1.5, p.x));
        base = mix(base, red, tail_);
    }
    else if (k == 2) {
        base = vec3(0.026); rough = 0.5; gloss = 0.10;
        float r = spot.x / (rim + 0.052);
        base *= 1.0 + 0.6 * line(fract(r * 26.0) - 0.5, 0.1) * step(r, 0.97);
    }
    else if (k == 3) {
        // Black spokes, and the red line around the edge.
        base = vec3(0.022); gloss = 0.40; rough = 0.10;
        float r = spot.x / rim;
        gloss *= 1.0 - 0.75 * smoothstep(0.70, 0.80, r) * step(r, 0.975);
        float ring = smoothstep(0.978, 0.984, r);
        base = mix(base, red * 0.55, max(ring, step(r, 0.205) * step(0.125, r)));
        glow += red * ring * (0.04 + 0.7 * kick) * (1.0 - light);
    }
    else if (k == 4) { base = vec3(0.007); gloss = 0.02; rough = 0.6; }
    else if (k == 12) { base = vec3(0.021, 0.020, 0.021); gloss = 0.22; rough = 0.35; }
    else if (k == 5) { base = vec3(0.035); gloss = 0.7; rough = 0.06; }
    else if (k == 11) { base = vec3(0.30); gloss = 4.5; rough = 0.04; }
    else if (k == 13) { base = mix(vec3(0.42, 0.10, 0.03), vec3(0.55, 0.36, 0.22), 0.5 + 0.5 * sin(spot.y * 22.0)); gloss = 1.4; glow += vec3(1.0, 0.42, 0.16) * (mix(0.22, 0.02, light) + rev * 0.6); }
    else if (k == 15) { base = vec3(0.035); gloss = 1.0; rough = 0.02; glow += vec3(1.0, 0.96, 0.88) * (1.5 * (1.0 - light) + rev * 1.5) * pow(max(dot(n, look), 0.0), 9.0); }
    else if (k == 19) {
        // The tubes: ribbed carbon over the lamp, dark and glossy in the bowl.
        float ribs = 0.5 + 0.5 * cos(spot.y * 6.2832 * 34.0);
        base = carbon * (0.7 + 0.9 * ribs); gloss = mix(0.30, 0.42, light); rough = 0.05;
    }
    else if (k == 20) { base = vec3(0.010); gloss = 0.24; rough = 0.10; }
    else if (k == 18) {
        // Clear glass over silver, with a ring of diodes.
        float r = spot.x / 0.046, dots = smoothstep(0.75, 0.3, length(vec2(fract(spot.y / 6.2832 * 26.0) - 0.5, (r - 0.86) * 4.2)) * 2.0);
        base = vec3(0.62) * (0.75 + 0.25 * sin(spot.y * 24.0) * step(r, 0.74)) + 0.35 * dots; gloss = 1.6; rough = 0.08;
        glow += vec3(1.0, 0.97, 0.92) * (0.10 + 0.5 * dots) * mix(0.45, 0.10, light);
    }
    else if (k == 17) {
        // Carbon, glossy; a steel mesh with the engine's room behind it.
        base = carbon * (0.65 + 0.9 * weave(p.zy)); gloss = mix(0.40, 0.34, light);
        float slot = clamp((side - 0.13) / 0.47, 0.0, 1.0);
        float edge = max(max(p.y - mix(0.692, 0.674, slot), mix(0.478, 0.526, slot) - p.y), side - 0.602), back = inside(edge);
        vec3 lk = vec3(look.x * course.x + look.z * course.y, look.y, look.z * course.x - look.x * course.y);
        vec2 q = p.zy + lk.zy / min(lk.x, -0.25) * 0.11;
        vec2 rod = vec2(abs(q.x), q.y) - vec2(0.200, 0.655), way = vec2(0.250, -0.105);
        float along = clamp(dot(rod, way) / dot(way, way), 0.0, 1.0), off = length(rod - way * along);
        vec3 room = vec3(0.012, 0.011, 0.010) * (0.5 + 1.5 * noise(q * 38.0));
        room = mix(room, vec3(0.020, 0.095, 0.50) * (0.75 + 0.25 * sin(along * 90.0)), smoothstep(0.017, 0.013, off));
        room = mix(room, vec3(0.50, 0.030, 0.022) * (0.6 + 0.4 * sin(length(vec2(abs(q.x) - 0.500, q.y - 0.560)) * 420.0)), smoothstep(0.031, 0.028, length(vec2(abs(q.x) - 0.488, q.y - 0.556))));
        vec2 net = abs(fract(vec2(p.z * 0.8 + p.y, p.z * 0.8 - p.y) * 52.0) - 0.5);
        float wire = smoothstep(0.36, 0.43, max(net.x, net.y));
        base = mix(base, mix(room, vec3(0.115, 0.105, 0.09), wire), back);
        gloss = mix(gloss, 0.5 * wire, back);
        base *= 1.0 - 0.8 * line(edge, 0.004);
        vec2 sign_ = vec2((p.z - 0.385) / 0.20, (p.y - 0.437) / 0.056);
        if (all(greaterThan(sign_, vec2(0.0))) && all(lessThan(sign_, vec2(1.0)))) base = mix(base, vec3(0.80), texture(marks, vec2(sign_.x, 1.0 - sign_.y)).a);
        base *= 1.0 - 0.75 * inside(max(side - 0.262, abs(p.y - 0.432) - 0.030));
        thin = 0.55 + 0.45 * smoothstep(0.30, 0.50, p.y);
    }
    else if (k == 16) { base = vec3(0.012); gloss = 1.1; rough = 0.02; }
    else if (k == 14) {
        // The oval, with a dark band across for the name.
        float d = length(vec2((p.x - 1.795) / 0.0235, p.z / 0.056));
        float dark = max(smoothstep(0.80, 0.84, d) * step(d, 0.92), step(abs(p.x - 1.795), 0.0035) * step(abs(p.z), 0.034) * step(0.3, abs(fract(p.z * 90.0) - 0.5) + 0.12));
        base = vec3(mix(0.42, 0.02, dark)); gloss = 0.9; rough = 0.08;
    }
    else if (k == 6) {
        // A silvered bowl cut in facets, alight at dusk.
        float r = spot.x / 0.041, sector = floor(spot.y / 6.2832 * 14.0), facet = hash(sector + floor(r * 3.0) * 17.0);
        n = normalize(n + 0.35 * (facet - 0.5) * vec3(sin(spot.y), cos(spot.y), 0.3));
        base = vec3(0.08 + 0.42 * facet); gloss = 1.2 + 2.6 * facet; rough = 0.10;
        glow += vec3(1.0, 0.95, 0.84) * (0.25 + 0.75 * facet) * (mix(1.15, 0.05, light) + rev * 1.8 + kick * 0.5) * (0.35 + 1.1 * smoothstep(0.55, 0.0, r));
    }
    else if (k == 7) { base = red * 0.3; gloss = 0.8; glow += red * (mix(0.9, 0.30, light) + kick * 1.3 + rev); }
    else if (k == 8) { base = red * 0.45; gloss = 0.3; }
    else if (k == 9) { base = vec3(mix(0.010, 0.30, smoothstep(0.0332, 0.0340, spot.x) * smoothstep(0.0363, 0.0357, spot.x))); gloss = 0.25; rough = 0.25; glow += vec3(1.0, 0.45, 0.15) * rev * 1.3 * smoothstep(0.05, 0.03, spot.x); }
    else if (k == 10) { base = vec3(0.045) * (0.8 + 0.3 * sin(spot.x * 700.0)); gloss = 0.25; rough = 0.25; }

    // Neutral light, or the theme would dye the paint.
    vec3 key = sunshine(), fill = shade(n);
    key = mix(key, vec3(dot(key, vec3(0.30, 0.59, 0.11))) * vec3(1.03, 1.0, 0.95), 0.72);
    fill = mix(fill, vec3(dot(fill, vec3(0.30, 0.59, 0.11))) * vec3(0.97, 1.0, 1.05), 0.72);
    key *= mix(1.0, 0.70, light);
    vec3 col = base * (key * max(dot(n, sun), 0.0) * reach + fill + lanterns(world, n)) * thin;
    // Lacquer over all of it.
    float face = max(dot(n, look), 0.0), mirror = gloss * (0.045 + 0.80 * pow(1.0 - face, 5.0) + 0.05);
    vec3 r = reflect(-look, n);
    vec3 seen = around(r, rough);
    seen = mix(seen, vec3(dot(seen, vec3(0.30, 0.59, 0.11))) * vec3(0.95, 1.0, 1.07), 0.85);
    col += seen * mirror * mix(1.7, 1.25, light) * mix(0.35, 1.0, thin);
    float hot = pow(max(dot(r, sun), 0.0), mix(900.0, 30.0, rough));
    col += sunshine() * hot * gloss * reach * mix(3.4, 0.35, rough);
    // The pearl in the white.
    if (body > 0.5) col += mix(vec3(0.9, 0.7, 0.6), vec3(0.6, 0.8, 0.9), face) * 0.05 * (1.0 - face) * gloss;
    col += glow;
    COLOR_SUM = vec4(col, 1.0);
}
