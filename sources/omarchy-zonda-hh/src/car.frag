VARYING vec3 world;
VARYING vec3 turned;
VARYING vec2 spot;
VARYING vec2 kind;
VARYING vec3 own;

VARYING vec3 lampsA;
VARYING vec3 lampsB;
/*B*/VARYING float shoulder;
/*b*/
@common
/*T*/@street
/*t*/// The marks near the car, one to a column: `lampN` has the light of each and how far
// ahead it stands, `poseN` its turn and the middle of the road there.
vec4 lamp(int i) { return i < 4 ? lamp0[i] : i < 8 ? lamp1[i - 4] : lamp2[i - 8]; }
vec4 pose(int i) { return i < 4 ? pose0[i] : i < 8 ? pose1[i - 4] : pose2[i - 8]; }
/*Q*/// Those that a ray from p meets, as light: two squares, one in the other.
vec3 portals(vec3 p, vec3 d, float rough)
{
    vec3 sum = vec3(0.0);
    float way = d.x < 0.0 ? -1.0 : 1.0, run = max(abs(d.x), 0.02), at_ = fract(here.x / GATE) + p.x / GATE;
    int first = int(way > 0.0 ? ceil(at_) : floor(at_)) + 5;
    for (int i = 0; i < 4; ++i) {
        int j = first + int(way) * i;
        if (j < 0 || j > 11) break;
        vec4 l = lamp(j);
        float t = abs(l.w - p.x) / run;
        if (t > 90.0) break;
        if (l.r + l.g + l.b <= 0.0) continue;
        vec4 w = pose(j);
        vec2 h = vec2(p.z + d.z * t, p.y + d.y * t) - w.zw - vec2(0.0, HUB);
        if (h.y < -HUB) continue;
        h = abs(vec2(h.x * w.x + h.y * w.y, h.y * w.x - h.x * w.y)) / SIZE;
        float c = max(h.x, h.y), wide = 0.55 + t * (0.012 + rough * 0.25) / run;
        vec2 e = (vec2(c) - vec2(7.0, 5.0)) / wide;
        sum += l.rgb * (exp(-e.x * e.x) + exp(-e.y * e.y)) * min(1.0, 0.9 / wide) * exp(-t * 0.018);
    }
    return sum;
}
/*q*/// At night the clouds are too dark for the clear coat to show, and what the road
// mirrors is too faint for them.
#define CLOUDS (/*N*/light > 0.02/*n*//*F*/false/*f*/)
// How far the mirrored way turns from a pixel to the next: a tube thinner than that
// is drawn wider and dimmer, or the bends of the paint would break it into dots.
float foot;
// What the lacquer mirrors at p: the sky, the glow of the city, the gates and the
// strips of light as they go by, and the road below.
vec3 around(vec3 p, vec3 d, float rough)
{
    float soft = max(0.02 + rough * 0.4, foot);
    // Only the half that shows, and both where they meet.
    float mid_ = -here.w;
    vec3 c = vec3(0.0);
    if (d.y > -soft) {
        vec3 over = vec3(d.x, max(d.y, 0.0), d.z);
        c = (CLOUDS ? clouded(over, clouds(over)) : heaven(over)) * mix(0.8, 1.0, light);
        c += mix(gas(hueB.rgb), gas(hueA.rgb), 0.5 + 0.5 * d.z) * exp(-abs(d.y) * 11.0) * mix(0.30, 0.10, light) * (1.0 + bass);
        // The marks go by, and the walls.
        float wall = max(0.5, 7.5 + (d.z < 0.0 ? p.z - mid_ : mid_ - p.z)) / max(abs(d.z), 1e-3);
        float x = p.x + d.x * min(wall, 60.0), high = p.y + d.y * wall;
/*Q*/        c += portals(p, d, rough) * 0.90 * power();
/*q*//*U*/        // The strips on the walls.
        float thin_ = 0.070 + wall * (0.010 + rough * 0.2), strip = max(thin_, wall * foot), upper = (high - 0.80) / strip, lower = (high - 0.42) / strip;
        c += tint((here.x + x) / GATE) * (thin_ / strip) * (exp(-upper * upper) * 1.3 + exp(-lower * lower) * (0.3 + 1.2 * bass)) * power() * exp(-wall * 0.02);
/*u*//*V*/        // The rim of the rail, and the curtain of light that stands on it.
        float thin_ = 0.070 + wall * (0.010 + rough * 0.2), strip = max(thin_, wall * foot), upper = (high - 0.94) / strip;
        vec3 veil = bow(shimmer(here.x + x, 0.0) + 0.10 + 0.05 * high);
        c += veil * ((thin_ / strip) * exp(-upper * upper) * 1.2 + smoothstep(0.8, 1.2, high) * exp(-max(high - 0.9, 0.0) * 0.30) * (0.16 + 0.25 * mid) * (0.6 + 0.4 * sin((here.x + x) * 1.9))) * power() * exp(-wall * 0.02);
/*v*//*T*/        // The signs and windows of the street, over the walls.
        if (high > 1.0) c += street(p, d, p.z - mid_, rough) * 0.9;
/*t*/        if (d.y >= soft) return c;
    }
    // Wet asphalt, with the tubes along its edges and the car's own light.
    float down = min(abs(p.y) / max(-d.y, 1e-3), 200.0), side = p.z + d.z * down - mid_, ahead = p.x + d.x * down;
    vec3 ground = mix(mix(sky.rgb, ink.rgb, 0.08) * 0.30, mix(sky.rgb, vec3(0.10), 0.80) * 0.60, light);
    float edge = 0.10 + down * 0.05, broad = max(edge, down * foot), off = (abs(side) - 5.86) / broad;
/*U*/    ground += tint((here.x + ahead) / GATE) * (edge / broad) * exp(-off * off) * 1.5 * power() * exp(-down * 0.05);
/*u*//*V*/    ground += bow(shimmer(here.x + ahead, side)) * (0.20 + 0.18 * sin((here.x + ahead) * 6.2831853 / 24.0 + side) + (edge / broad) * exp(-off * off) * 0.9) * step(abs(side), 7.0) * power() * exp(-down * 0.05);
/*v*/    ground += gas(hueA.rgb) * exp(-down * down * 1.6) * (0.10 + 0.35 * bass + 0.25 * nitro) * mix(1.0, 0.3, light);
    return mix(ground, c, smoothstep(-soft, soft, d.y));
}
// How much of the car a pixel covers: every edge is as soft as that.
float px;
float line(float d, float wide) { return 1.0 - smoothstep(wide, wide + px * 1.5, abs(d)); }
float inside(float d) { return 1.0 - smoothstep(-0.5, 0.5, d / px); }
// Twill: ribs on the slant, each crossed by its threads. Far off only their mean is left.
float weave(vec2 p)
{
    float q = (p.x + p.y) * 95.0, w = px * 134.0, rib = 0.5 + 0.5 * sin(q * 6.2832);
    float t = (p.x - p.y) * 190.0, thread = 0.80 + 0.20 * step(0.5, fract(t));
    rib = smoothstep(0.25, 0.75, rib) * mix(0.90, thread, smoothstep(0.6, 0.2, px * 268.0));
    return mix(0.45, rib, smoothstep(0.75, 0.25, w));
}
/*N*/SHARED_VARS { float reach; };
void DIRECTIONAL_LIGHT() { SHARED.reach = SHADOW_CONTRIB; }
void AMBIENT_LIGHT() {}
void SPECULAR_LIGHT() {}
/*n*/
// How far a place (side given as z > 0) is out of the nearest lamp tube, and out of the web between the three.
vec2 pods(vec3 p)
{
    vec3 d = normalize(vec3(0.971, -0.198, -0.132)), a = p - vec3(1.935, 0.592, 0.797), b = p - vec3(1.980, 0.567, 0.625), c = p - vec3(2.075, 0.488, 0.709);
    float u = length(a - d * dot(a, d)) - 0.070, v = length(b - d * dot(b, d)) - 0.070, w = length(c - d * dot(c, d)) - 0.043;
    float k = 0.030, h = clamp(0.5 + 0.5 * (v - u) / k, 0.0, 1.0), m = mix(v, u, h) - k * h * (1.0 - h);
    h = clamp(0.5 + 0.5 * (w - m) / k, 0.0, 1.0);
    return vec2(min(min(u, v), w), mix(w, m, h) - k * h * (1.0 - h));
}
// The opening in the front wing behind the wheel, wide ahead and round behind.
float gill(vec3 p)
{
    float side = abs(p.z), t = clamp((p.x - 1.085) / 0.305, 0.0, 1.0);
    vec2 q = vec2(abs(p.x - 1.2375) - 0.1275, abs(side - mix(0.752, 0.757, t)) - mix(0.030, 0.108, sqrt(t)));
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - 0.022;
}
// A window with round corners.
float pane(vec2 p, vec2 half_, float r) { vec2 q = abs(p) - half_ + r; return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r; }
// Six-sided wire: 0 in the middle of a cell, 0.5 on the wire.
float comb(vec2 p)
{
    const vec2 s = vec2(1.0, 1.7320508);
    vec2 a = mod(p, s) - s * 0.5, b = mod(p + s * 0.5, s) - s * 0.5, q = abs(dot(a, a) < dot(b, b) ? a : b);
    return max(q.x, dot(q, s * 0.5));
}
void MAIN()
{
    px = max(length(dFdx(own)), length(dFdy(own))) + 1e-6;
    /*N*/SHARED.reach = 1.0;/*n*/
/*C*/    {
        vec3 p = own;
        float side = abs(p.z);
        // The arches, and the cockpit with its open top.
        if (length(p.xy - vec2(1.365, 0.335)) < 0.372 && side > 0.80) discard;
        if (length(p.xy - vec2(-1.365, 0.355)) < 0.398 && side > 0.80) discard;
        // The tubes of the lamps go through the wing, and the tail has a face of its own.
        if (p.x > 1.6 && pods(vec3(p.xy, side)).x < -0.0015) discard;
        if (p.x < -1.86 && side < 0.846 && p.y < 0.748 - 0.046 * pow(max(0.0, (side - 0.808) / 0.050), 2.4)) discard;
        float bow = side / 0.648;
        if (p.y > 0.60 && p.x > -0.450 + 2.0 * side * side * side && side < mix(0.505, 0.655, smoothstep(0.50, 1.00, p.x)) && p.x < 1.488 - 0.484 * pow(bow, 2.83)) discard;
    }
/*c*/    /*N*/BASE_COLOR = vec4(1.0);
}
void POST_PROCESS()
{/*n*/
    vec3 n = turned / max(length(turned), 1e-5), look = normalize(CAMERA_POSITION - world), p = own;
    bool facing = dot(n, look) >= 0.0;
    if (!facing) n = -n;
    int k = int(kind.x + 0.5);
    float reach = /*N*/SHARED.reach/*n*//*F*/1.0/*f*/, side = abs(p.z), gloss = 0.0, rough = 0.0, thin = 1.0, flake = 0.0;
    // The car is what it is under any theme: blue over bare carbon.
    const vec3 blue = vec3(0.010, 0.060, 0.560), red = vec3(0.60, 0.024, 0.016), hide = vec3(0.105, 0.165, 0.330);
    vec3 base = blue, glow = vec3(0.0);
    // Ribs that meet in an arrow along the middle.
    vec2 fibre = vec2(p.x, side);

/*B*/    {
        gloss = 1.0;
        flake = 1.0;
        // The arrow on the bonnet, from the tip of the nose to the foot of the
        // screen; then the shoulders of the doors and the deck over the engine.
        // Each of its places is only worked out where it is.
        float edge = shoulder, black = max(inside(side - edge) * step(0.30, p.y), inside(p.y - 0.125));
        float vent = 0.0, low_ = 0.0, hid = 0.0, mouth = 0.0, frame = 0.0, rim_ = 0.0, hem = 0.0;
        bool nose = p.x > 1.55, flank = abs(p.x) < 1.06, tail = p.x < -1.68;
        if (nose) {
            // The post between the two halves of the grille.
            black = max(black, inside(side - 0.040) * step(2.0, p.x) * step(p.y, 0.40));
            // The mouth: wide at the splitter, with its ends leaning in.
            float brow = 0.300 - 0.045 * smoothstep(0.60, 0.86, side), jaw = max(p.y - brow, side - mix(0.880, 0.660, clamp((p.y - 0.13) / 0.16, 0.0, 1.0)));
            mouth = inside(jaw) * step(1.93, p.x);
            black = max(black, mouth);
            // The panel between the wheel and the end of the nose.
            vent = inside(max(max(p.y - 0.292, 0.125 - p.y), p.x - (1.985 + (p.y - 0.18) * 1.15))) * step(1.70, p.x) * step(0.82, side);
            // A black rim around the tubes of the lamps, and the web that joins them.
            vec2 pod = pods(vec3(p.xy, side));
            rim_ = inside(min(pod.x - 0.005, pod.y)) * step(1.6, p.x);
        }
        if (flank) {
            // The flank under the doors: from the front wheel up to the rear one.
            hem = 0.352 + 0.066 * smoothstep(0.95, 0.0, p.x) + 0.062 * smoothstep(0.05, -1.0, p.x);
            low_ = inside(p.y - hem) * step(-1.02, p.x) * step(p.x, 1.02) * step(0.5, side);
            black = max(black, low_);
        }
        if (tail) {
            // The tail is carbon from lamp to lamp, and under the wings behind the wheels.
            float aft = step(p.x, -1.70), panel = step(p.x, -1.86) * inside(max(p.y - 0.757, side - mix(0.862, 0.812, smoothstep(0.60, 0.75, p.y))));
            hid = aft * step(p.y, 0.757) * step(side, 0.80);
            black = max(black, max(max(panel, aft * inside(p.y - 0.597)), hid));
            if (panel > 0.5) fibre = p.zy;
        }
        if (low_ > 0.5 || vent > 0.5) fibre = p.xy;
        // The opening behind the wheel: a frame of carbon and six slats.
        bool vents = p.y > 0.6 && p.x > 0.9 && p.x < 1.50;
        float g = vents ? gill(p) : 1.0, open = inside(g);
        frame = inside(g - 0.020);
        vec3 carbon = vec3(0.0);
        if (max(max(black, vent), max(rim_, frame)) > 0.0) carbon = mix(vec3(0.010, 0.011, 0.014), vec3(0.060, 0.064, 0.078), weave(fibre));
        base = mix(base, carbon, max(black, vent));
        base *= 1.0 - 0.80 * inside(side - 0.040) * step(2.0, p.x) * step(p.y, 0.335);
        flake *= 1.0 - max(black, vent);
        gloss = mix(1.0, mix(0.55, 0.62, light), max(black, vent));
        gloss = mix(gloss, mix(0.45, 0.36, light), low_);
        // Behind the panels of the tail there is only the dark.
        base *= 1.0 - 0.9 * hid; gloss *= 1.0 - hid;
        if (low_ > 0.0) {
            // The hollow in the flank, with a lit edge where the skin turns in.
            float roofed = p.y - (0.400 + (p.x - 0.04) * 0.34 - 0.10 * smoothstep(-0.35, -0.75, p.x) * 0.3), front = p.x - (0.085 + 0.12 * (0.30 - p.y));
            float hollow = low_ * inside(max(roofed, front)) * step(0.175, p.y), deep = smoothstep(-0.85, 0.02, p.x);
            gloss *= 1.0 - 0.95 * hollow * deep;
            base *= 1.0 - 0.95 * hollow * deep;
            base += vec3(0.050, 0.055, 0.070) * line(max(roofed, front), 0.005) * low_ * step(0.175, p.y) * (0.35 + 0.65 * deep);
        }
        // A rim of bare cloth where the carbon ends on the bonnet.
        base *= 1.0 - 0.55 * line(side - edge, 0.0022) * step(0.5, p.y) * step(p.x, 2.2) * (1.0 - low_);
        if (p.x > 0.88 && p.x < 1.90 && p.y > 0.5) {
            // The seam around the drop that carries the badge.
            float u = clamp((p.x - 1.470) / 0.405, 0.0, 1.0), drop = side - 0.082 * pow(max(0.0, 1.0 - pow(u, 2.6)), 0.75);
            base *= 1.0 - 0.9 * inside(drop - 0.006) * step(1.48, p.x) * step(p.x, 1.885);
            // The dark channel at the foot of the screen.
            float bow = side / 0.648, foot = p.x - (1.488 - 0.484 * pow(bow, 2.83));
            float gutter = inside(foot - 0.055) * step(-0.02, foot) * step(0.6, p.y) * step(0.9, p.x) * step(side, 0.66);
            base *= 1.0 - 0.85 * gutter; gloss *= 1.0 - 0.6 * gutter;
        }
        if (vent > 0.0) {
            // Wire in the corners of the nose, under a bright strip.
            float wire = smoothstep(0.36, 0.45, comb(vec2(p.x * 0.7 + side, p.y) * vec2(62.0, 62.0))), fade = smoothstep(1.6, 0.6, px * 62.0);
            float net = vent * inside(p.y - 0.268) * inside(0.140 - p.y);
            base = mix(base, vec3(0.070, 0.074, 0.084) * mix(0.35, wire, fade), net);
            gloss *= 1.0 - net * (1.0 - 0.35 * wire * fade);
            base = mix(base, vec3(0.42), vent * line(p.y - 0.279, 0.0035));
        }
        base = mix(base, carbon * 0.8, rim_);
        flake *= 1.0 - rim_;
        gloss = mix(gloss, 0.45, rim_);
        if (mouth > 0.0) {
            // The grille: wire over the dark, left plain at its ends for the lamps.
            float wire = smoothstep(0.38, 0.45, comb(p.zy * vec2(46.0, 52.0))), net = mouth * step(0.045, side) * step(side, 0.640) * step(0.125, p.y);
            float fade = smoothstep(1.6, 0.6, px * 46.0);
            base = mix(base, vec3(0.055, 0.058, 0.066) * mix(0.30, wire, fade), net);
            gloss *= 1.0 - net * (1.0 - 0.35 * wire * fade);
            float plain = mouth * step(0.640, side);
            base = mix(base, vec3(0.006), plain); gloss = mix(gloss, 0.30, plain);
        }
        if (vents) {
            base = mix(base, carbon, frame); flake *= 1.0 - frame;
            float slat = smoothstep(0.62, 0.70, abs(fract(p.x * 22.0) - 0.5) * 2.0);
            base = mix(base, mix(vec3(0.004), carbon * 0.9, slat), open);
            gloss *= 1.0 - open * (1.0 - 0.4 * slat);
        }
        if (flank) {
            // Seams: the door, the post ahead of the rear wheel, the step of the deck.
            float seam = line(p.x + 0.090 + 0.05 * (side - 0.8), 0.0028) * step(hem, p.y) * step(0.62, side);
            seam = max(seam, line(p.x + 0.885, 0.0028) * low_);
            seam = max(seam, line(p.x - 1.020 + 0.10 * max(p.y - 0.55, 0.0), 0.0025) * step(0.70, side) * step(hem, p.y));
            seam = max(seam, line(p.y - hem, 0.0035) * step(-1.02, p.x) * step(p.x, 1.02) * step(0.8, side));
            seam = max(seam, line(p.x + 0.625 + 0.18 * (side - 0.55), 0.0060) * step(side, edge) * step(0.6, p.y));
            seam = max(seam, inside(length(p.xy - vec2(-0.085, 0.735)) - 0.010) * step(0.8, side));
            base *= 1.0 - 0.88 * seam;
            gloss *= 1.0 - seam;
            // The cap of the tank, on the right shoulder.
            float cap = length(p.xz - vec2(-0.226, 0.700)) - 0.034;
            if (p.y > 0.6 && cap < 0.02) { base = mix(base, vec3(0.55), inside(cap) * (1.0 - 0.8 * line(cap + 0.012, 0.002))); gloss = mix(gloss, 1.6, inside(cap)); flake *= 1.0 - inside(cap); }
        }
        // Its name, small, behind the door.
        vec2 name = vec2((p.z > 0.0 ? p.x + 0.95 : -0.71 - p.x) / 0.24, (p.y - 0.500) / 0.060);
        if (side > 0.8 && all(greaterThan(name, vec2(0.0))) && all(lessThan(name, vec2(1.0))))
            base = mix(base, vec3(0.70), textureLod(marks, vec2(name.x, 1.0 - name.y), max(0.0, log2(px * 2133.0))).a * 0.9);
        // The lips of the arches.
        float lip = min(length(p.xy - vec2(1.365, 0.335)) - 0.372, length(p.xy - vec2(-1.365, 0.355)) - 0.398);
        if (side > 0.80) base *= mix(0.30, 1.0, smoothstep(0.003, 0.010, lip));
        thin = 0.50 + 0.50 * smoothstep(0.10, 0.42, p.y);
        // Its inner side, seen through the cockpit.
        if (dot(turned, look) > 0.0) { base = vec3(0.012); gloss = 0.0; flake = 0.0; glow = vec3(0.0); }
    }
/*b*//*P*/    if (k == 1 || k == 21) {
        base = mix(vec3(0.010, 0.011, 0.014), vec3(0.060, 0.064, 0.078), weave(abs(n.z) > 0.7 ? p.xy : abs(n.x) > 0.8 ? p.zy : fibre));
        gloss = mix(0.40, 0.55, light) * max(smoothstep(0.05, 0.50, p.y), step(1.6, p.x)); thin = 0.40 + 0.60 * max(smoothstep(0.10, 0.50, p.y), step(1.6, p.x));
        if (k == 21) {
            // Two windows over the engine, five slots in each under wire, and the lid behind them.
            float t = clamp((-p.x - 0.55) / 0.46, 0.0, 1.0), far = mix(0.372, 0.238, t), mid = 0.5 * (0.050 + far);
            vec2 q = vec2(p.x + 0.775, side - mid);
            float win = pane(q, vec2(0.236, 0.5 * (far - 0.050)), 0.030);
            float slot = pane(vec2((fract((p.x + 1.000) / 0.0905) - 0.5) * 0.0905, side - mid), vec2(0.031, 0.5 * (far - 0.050) - 0.022), 0.026);
            float hole = inside(max(slot, abs(q.x) - 0.2262));
            float wire = smoothstep(0.36, 0.44, comb(vec2(p.x, p.z) * 105.0)), fade = smoothstep(1.4, 0.5, fwidth(p.x * 105.0));
            // What lies under it: bright trumpets and dark between them.
            vec2 e = p.xz + look.xz / max(look.y, 0.25) * -0.05;
            float pipe_ = abs(fract(e.x * 11.05 + 0.5) - 0.5) * 2.0, shine = smoothstep(0.95, 0.10, pipe_) * (0.45 + 0.55 * noise(e * vec2(14.0, 30.0)));
            vec3 engine = vec3(0.004) + vec3(0.42, 0.44, 0.48) * shine * smoothstep(0.30, 0.10, abs(abs(e.y) - 0.18));
            base = mix(base, mix(engine, vec3(0.05), mix(0.35, wire, fade)), hole);
            gloss *= 1.0 - 0.9 * hole;
            glow += mix(vec3(1.0, 0.35, 0.08), vec3(1.0), 0.1) * hole * shine * rev * 0.5;
            // The lid narrows to the tail.
            float lid = max(max(p.x + 1.065, -1.700 - p.x), side - mix(0.196, 0.112, clamp((-p.x - 1.065) / 0.635, 0.0, 1.0)));
            float cut = max(max(line(win, 0.0022), line(lid, 0.0022)), 0.0);
            base *= 1.0 - 0.85 * cut; gloss *= 1.0 - 0.8 * cut;
            // Rivets.
            float bolt = min(length(vec2(p.x + 0.505, side - 0.385)), length(vec2(p.x + 1.03, side - 0.215))) - 0.007;
            base = mix(base, vec3(0.6), inside(bolt));
        } else if (p.x < -1.79 && p.x > -2.07 && p.y > 0.94) {
            // Rivets along the blade.
            float bolt = length(vec2(abs(p.x + 1.935) - 0.095, abs(abs(p.z) - 0.40) - 0.20)) - 0.006;
            base = mix(base, vec3(0.6), inside(bolt));
        }
    }
    else if (k == 2) {
        base = vec3(0.026); rough = 0.5; gloss = 0.10;
        float r = spot.x / (rim + 0.052);
        base *= 1.0 + 0.6 * line((fract(r * 26.0) - 0.5) * 0.0135, 0.00135) * step(r, 0.97);
    }
    else if (k == 3) {
        // Dark spokes in a polished lip.
        float r = spot.x / rim, ring = smoothstep(0.955, 0.965, r);
        base = mix(vec3(0.036, 0.037, 0.041), vec3(0.26), ring); gloss = mix(0.55, 1.5, ring); rough = 0.10;
        gloss *= 1.0 - 0.75 * smoothstep(0.70, 0.80, r) * step(r, 0.955);
        base = mix(base, vec3(0.45), step(r, 0.205) * step(0.150, r));
        // Seven pairs of thin spokes: turning, they run into a disc, and the brakes show through it.
        float turn_ = spot.y / 6.2832 * 7.0, spoke = abs(abs(fract(turn_) - 0.5) / 7.0 * 6.2832 * r - mix(0.050, 0.105, smoothstep(0.25, 1.0, r)));
        float gap = step(0.27, r) * step(r, 0.925), open_ = gap * (0.30 + 0.62 * smoothstep(0.020, 0.115, spoke));
        vec3 disc = vec3(0.030) + vec3(1.0, 0.16, 0.02) * rise.w * mix(0.9, 0.5, light) * smoothstep(0.38, 0.50, r) * smoothstep(0.82, 0.74, r);
        base = mix(base, vec3(0.012), open_); gloss *= 1.0 - 0.7 * gap;
        glow += disc * open_;
        glow += tint(here.x / GATE) * ring * (0.18 + 0.9 * kick) * mix(0.8, 0.25, light);
    }
    else if (k == 4) { base = vec3(0.007); gloss = 0.02; rough = 0.6; }
    else if (k == 12) {
        // Seats: blue hide, quilted in diamonds, between black bolsters.
        float a = abs(spot.y - 0.5) * 2.0, pad = inside((a - 0.66 + 0.10 * smoothstep(0.7, 1.0, spot.x)) * 0.25);
        vec2 q = abs(fract(vec2(spot.x * 13.0 + spot.y * 7.0, spot.x * 13.0 - spot.y * 7.0)) - 0.5);
        float stitch = smoothstep(0.42, 0.49, max(q.x, q.y)) * smoothstep(0.52, 0.62, abs(spot.x - 0.62) + 0.45 * a);
        float disc_ = length(vec2((spot.x - 0.68) * 1.5, spot.y - 0.5)), ring = line((disc_ - 0.23) * 0.5, 0.002) + line((disc_ - 0.14) * 0.5, 0.002);
        pad *= smoothstep(0.86, 0.84, spot.x);
        base = mix(vec3(0.016, 0.017, 0.022), hide * (1.0 - 0.45 * stitch - 0.35 * min(ring, 1.0)), pad); gloss = 0.16; rough = 0.35;
    }
    else if (k == 23) { base = hide; gloss = 0.16; rough = 0.35; }
    else if (k == 24) { base = vec3(0.20, 0.062, 0.018) * (0.75 + 0.5 * noise(vec2(spot.y * 3.0, spot.x * 9.0))); gloss = 1.0; rough = 0.03; }
    else if (k == 5) { base = vec3(0.035); gloss = 0.7; rough = 0.06; }
    else if (k == 11) { base = vec3(0.30); gloss = 4.5; rough = 0.04; }
    else if (k == 22) { base = vec3(0.34, 0.35, 0.37); gloss = 3.6; rough = 0.08; }
    else if (k == 13) { base = mix(vec3(0.42, 0.10, 0.03), vec3(0.55, 0.36, 0.22), 0.5 + 0.5 * sin(spot.y * 22.0)); gloss = 1.4; glow += vec3(1.0, 0.42, 0.16) * (mix(0.22, 0.02, light) + rev * 0.6); }
    else if (k == 15) { base = vec3(0.10); gloss = 1.4; rough = 0.02; glow += vec3(1.0, 0.97, 0.92) * (1.5 * (1.0 - light) + 0.10 + rev * 1.5) * pow(max(dot(n, look), 0.0), 9.0); }
    else if (k == 19) {
        // The tubes: ribbed carbon over the lamp, dark and glossy in the bowl.
        float ribs = 0.5 + 0.5 * cos(spot.y * 6.2832 * 34.0);
        base = mix(vec3(0.008), vec3(0.052, 0.055, 0.066), ribs); gloss = mix(0.40, 0.55, light); rough = 0.05;
    }
    else if (k == 20) {
        // The round of the pipes: satin, a bright lip, and the dark behind them.
        float r = spot.x;
        float satin = step(0.1225, r), bright = step(0.1180, r) * (1.0 - satin);
        base = mix(mix(vec3(0.004), vec3(0.62), bright), vec3(0.070, 0.070, 0.066), satin);
        gloss = mix(mix(0.05, 3.2, bright), 1.25, satin); rough = mix(0.05, 0.10, satin);
        glow += vec3(1.0, 0.30, 0.08) * rev * 0.35 * step(r, 0.1180) * smoothstep(0.02, 0.10, r);
    }
    else if (k == 18) {
        // Clear glass over silver, with a ring of diodes.
        float r = spot.x / 0.046, dots = smoothstep(0.75, 0.3, length(vec2(fract(spot.y / 6.2832 * 26.0) - 0.5, (r - 0.86) * 4.2)) * 2.0);
        base = vec3(0.62) * (0.75 + 0.25 * sin(spot.y * 24.0) * step(r, 0.74)) + 0.35 * dots; gloss = 1.6; rough = 0.08;
        glow += vec3(1.0, 0.97, 0.92) * (0.10 + 0.5 * dots) * mix(0.45, 0.10, light);
    }
    else if (k == 25) {
        // The third light: eight cells behind red glass, a screw at each end.
        float u = p.z / 0.195, cell = pow(0.5 + 0.5 * cos((p.z - 0.0245) / 0.0490 * 6.2832), 2.0) * smoothstep(0.90, 0.84, abs(u));
        float grid = 0.80 + 0.20 * step(0.35, fract(p.z * 330.0)) * step(0.35, fract(p.y * 330.0));
        base = red * 0.45; gloss = 0.9;
        glow += mix(vec3(0.85, 0.030, 0.008), vec3(1.0, 0.24, 0.020), cell) * (0.42 + 1.0 * cell) * grid * (mix(0.75, 0.45, light) + rise.w * 2.2 + rev * 0.5);
        float screw = length(vec2(abs(p.z) - 0.182, p.y - 0.7655)) - 0.0042;
        base = mix(base, vec3(0.55), inside(screw)); glow *= 1.0 - inside(screw);
    }
    else if (k == 17) {
        // Carbon, glossy; six-sided wire with the engine's room behind it.
        base = mix(vec3(0.007, 0.009, 0.014), vec3(0.036, 0.043, 0.062), weave(p.zy)); gloss = mix(0.45, 0.42, light);
        // The windows: their inner ends lean away from the round, their outer ends close in.
        float slot = clamp((side - 0.13) / 0.47, 0.0, 1.0), top = mix(0.712, 0.682, slot), low_ = mix(0.470, 0.530, slot);
        float inner = sqrt(max(0.0, 0.0296 - (p.y - 0.608) * (p.y - 0.608)));
        vec2 q0 = vec2(max(inner + 0.012 - side, side - 0.602), max(p.y - top, low_ - p.y)) + 0.016;
        float edge = length(max(q0, 0.0)) + min(max(q0.x, q0.y), 0.0) - 0.016, back = inside(edge);
        vec2 q = p.zy + look.zy / min(look.x, -0.25) * 0.11;
        vec2 rod = vec2(abs(q.x), q.y) - vec2(0.200, 0.665), way = vec2(0.250, -0.120);
        float along = clamp(dot(rod, way) / dot(way, way), 0.0, 1.0), off = length(rod - way * along);
        vec3 room = vec3(0.010, 0.009, 0.009) * (0.5 + 1.5 * noise(q * 38.0));
        float coil = 0.5 + 0.5 * sin(along * 62.0 + rod.y * 40.0);
        room = mix(room, vec3(0.012, 0.150, 0.640) * (0.35 + 0.95 * coil), smoothstep(0.022, 0.016, off));
        vec2 rod2 = vec2(abs(q.x), q.y) - vec2(0.215, 0.575), way2 = vec2(0.150, -0.075);
        float along2 = clamp(dot(rod2, way2) / dot(way2, way2), 0.0, 1.0);
        room = mix(room, vec3(0.020, 0.300, 0.620) * 0.8, smoothstep(0.010, 0.006, length(rod2 - way2 * along2)));
        room = mix(room, vec3(0.50, 0.030, 0.022) * (0.6 + 0.4 * sin(length(vec2(abs(q.x) - 0.530, q.y - 0.560)) * 420.0)), smoothstep(0.029, 0.026, length(vec2(abs(q.x) - 0.528, q.y - 0.566))));
        room += vec3(1.0, 0.30, 0.08) * rev * 0.30 * smoothstep(0.35, 0.12, side);
        float wire = smoothstep(0.37, 0.45, comb(p.zy * vec2(62.0, 58.0))), fade = smoothstep(1.4, 0.5, fwidth(p.z * 62.0));
        base = mix(base, mix(room, vec3(0.085, 0.078, 0.066), mix(0.22, wire, fade)), back);
        gloss = mix(gloss, 0.6 * wire * fade, back);
        base *= 1.0 - 0.8 * line(edge, 0.004);
        // The place of the plate, with the name of the car on it.
        float plate = pane(vec2(p.z, p.y - 0.4335), vec2(0.258, 0.0225), 0.006);
        base = mix(base, vec3(0.006), inside(plate - 0.005)); gloss *= 1.0 - inside(plate - 0.005);
        base = mix(base, vec3(0.66, 0.66, 0.63), inside(plate));
        vec2 sign_ = vec2(p.z / 0.24 + 0.5, (p.y - 0.4115) / 0.044);
        if (all(greaterThan(sign_, vec2(0.0))) && all(lessThan(sign_, vec2(1.0)))) base = mix(base, vec3(0.012), texture(marks, vec2(sign_.x, 1.0 - sign_.y)).a);
        glow += vec3(0.66, 0.62, 0.52) * inside(plate) * dot(base, vec3(0.33)) * 0.35 * (1.0 - light);
        thin = 0.60 + 0.40 * smoothstep(0.30, 0.50, p.y);
    }
    else if (k == 16) {
        base = mix(vec3(0.010), vec3(0.070, 0.074, 0.088), weave(p.xz)); gloss = 0.9; rough = 0.02;
    }
    else if (k == 14) {
        // The oval, with a dark band across for the name.
        float d = length(vec2((p.x - 1.795) / 0.0235, p.z / 0.056));
        float dark = max(smoothstep(0.80, 0.84, d) * step(d, 0.92), step(abs(p.x - 1.795), 0.0035) * step(abs(p.z), 0.034) * step(0.3, abs(fract(p.z * 90.0) - 0.5) + 0.12));
        base = vec3(mix(0.62, 0.02, dark)); gloss = 0.9; rough = 0.08;
    }
    else if (k == 6) {
        // A silvered bowl cut in facets, alight at dusk.
        float r = spot.x / 0.041, sector = floor(spot.y / 6.2832 * 14.0), facet = hash(sector + floor(r * 3.0) * 17.0);
        n = normalize(n + 0.35 * (facet - 0.5) * vec3(sin(spot.y), cos(spot.y), 0.3));
        base = vec3(0.22 + 0.42 * facet); gloss = 1.4 + 2.6 * facet; rough = 0.10;
        glow += vec3(1.0, 0.96, 0.90) * (0.25 + 0.75 * facet) * (mix(1.15, 0.16, light) + rev * 1.8 + kick * 0.7) * (0.35 + 1.1 * smoothstep(0.55, 0.0, r));
    }
    else if (k == 7) { base = red * 0.3; gloss = 0.8; glow += red * (mix(1.1, 0.45, light) + rise.w * 2.6 + rev * 0.6); }
    else if (k == 9) { base = vec3(mix(0.006, 0.34, smoothstep(0.0350, 0.0358, spot.x) * smoothstep(0.0388, 0.0380, spot.x))); base *= mix(vec3(1.0), vec3(0.75, 0.62, 0.45), 0.5 + 0.5 * sin(spot.y * 2.0)); gloss = 0.35; rough = 0.25; glow += vec3(1.0, 0.45, 0.15) * rev * 1.3 * smoothstep(0.05, 0.03, spot.x); }
    else if (k == 10) { base = vec3(0.045) * (0.8 + 0.3 * sin(spot.x * 700.0)); gloss = 0.25; rough = 0.25; }

/*p*/    // Neutral light, or the theme would dye the paint.
    vec3 key = sunshine(), fill = shade(n);
    key = mix(key, vec3(dot(key, vec3(0.30, 0.59, 0.11))) * vec3(1.03, 1.0, 0.95), 0.72);
    fill = mix(fill, vec3(dot(fill, vec3(0.30, 0.59, 0.11))) * vec3(0.97, 1.0, 1.05), 0.72);
    key *= mix(1.10, 0.85, light); fill *= mix(1.10, 0.90, light);
    float sunny = max(dot(n, sun), 0.0) * reach, face = max(dot(n, look), 0.0);
    vec3 col = base * (key * sunny + fill + (facing ? lampsA : lampsB)) * thin;
    // The metal in the paint: brighter where it is looked at straight, darker at the edge.
    col = mix(col, col * (0.30 + 0.72 * face) * (0.62 + 0.38 * smoothstep(-0.3, 0.7, n.y)) + vec3(0.022, 0.110, 0.600) * pow(max(dot(n, normalize(look + sun)), 0.0), 7.0) * key * reach * 0.60, flake);
    // Lacquer over all of it.
    float mirror = gloss * (0.040 + 0.62 * pow(1.0 - face, 5.0) + 0.045);
    vec3 r = reflect(-look, n), seen = vec3(0.0);
    foot = length(fwidth(r));
    if (gloss + flake > 0.004) seen = around(world, r, rough);
    seen = mix(seen, vec3(dot(seen, vec3(0.30, 0.59, 0.11))) * vec3(0.95, 1.0, 1.07), 0.68);
    seen /= 1.0 + seen * 0.22;
    // The clear coat keeps the shapes of the clouds: only what is bright shows.
    mirror += flake * (0.100 + 0.24 * pow(1.0 - face, 3.0)) * mix(1.0, 0.62, light);
    seen = mix(seen, seen * smoothstep(0.12, 0.95, dot(seen, vec3(0.30, 0.59, 0.11)) * mix(2.4, 1.0, light)) * 1.25, flake);
    col += seen * mirror * mix(1.7, 1.15, light) * mix(0.35, 1.0, thin);
    float hot = pow(max(dot(r, sun), 0.0), mix(900.0, 30.0, rough));
    col += sunshine() * hot * gloss * reach * mix(3.4, 0.35, rough);
    col += glow;
    // Upside down in the wet road: gone where it is far from it.
    col = min(col, vec3(flip < 0.0 ? 1.1 : 5.0));
    if (flip < 0.0) col *= 0.85 * exp(min(world.y, 0.0) * 0.9);
    /*N*/COLOR_SUM/*n*//*F*/FRAGCOLOR/*f*/ = vec4(col, 1.0);
}
