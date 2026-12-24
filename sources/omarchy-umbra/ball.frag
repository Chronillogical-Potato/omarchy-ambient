VARYING vec3 world;
VARYING vec3 normal_;
VARYING vec3 body;
VARYING vec4 trait;
VARYING vec4 seen;

uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash(vec2 p) { ivec2 i = ivec2(floor(p + 0.5)); return float(scramble(uint(i.x) + scramble(uint(i.y) + 0x3c6ef372u)) >> 8) / 16777216.0; }
uint at3(vec3 p) { ivec3 i = ivec3(floor(p + 0.5)); return scramble(uint(i.x) * 0x9e3779b1u + uint(i.y) * 0x85ebca77u + uint(i.z) * 0xc2b2ae3du + 0x3c6ef372u); }
vec3 three(uint h) { return vec3(float(h & 1023u), float((h >> 10) & 1023u), float((h >> 20) & 1023u)) / 1023.0; }
// How loud the music is at t, from its lowest band (0) to its highest (1).
float heard(float t)
{
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i / 4][i % 4], spectrum[j / 4][j % 4], b - float(i));
}
// The colors of the place in a circle, as deep as the theme's own go.
vec3 deep_(vec3 c) { float low = min(c.r, min(c.g, c.b)); return mix(max(c - low * 0.78, 0.0) * 1.12, c * 0.92, light * 0.5); }
vec3 raw(int n) { return n < 3 ? (n == 0 ? hueR.rgb : n == 1 ? hueM.rgb : hueB.rgb) : n == 3 ? hueC.rgb : n == 4 ? hueG.rgb : n == 5 ? hueY.rgb : hueR.rgb; }
vec3 hue_(float n)
{
    n = mod(n + realm, 6.0);
    int i = int(n);
    return deep_(mix(raw(i), raw(i + 1), smoothstep(0.0, 1.0, n - float(i))));
}
// Mostly red and violet, then blue; green and gold are rare.
float pick(float h) { return h < 0.32 ? 0.0 : h < 0.56 ? 1.0 : h < 0.76 ? 2.0 : h < 0.84 ? 3.0 : h < 0.93 ? 4.0 : 5.0; }
vec3 violet() { return mix(hue_(1.0), hue_(2.0), 0.35); }
// The nearest of the points strewn in space: a number of its own, and how far the next one is.
vec4 cells(vec3 p, out float edge)
{
    vec3 i = floor(p - 0.5); float d1 = 9.0, d2 = 9.0; uint own = 0u;
    for (int k = 0; k < 8; ++k) {
        vec3 o = vec3(float(k & 1), float((k >> 1) & 1), float(k >> 2));
        uint h = at3(i + o);
        vec3 q = i + o + 0.5 + (three(h) - 0.5) * 0.62 - p;
        float d = dot(q, q);
        if (d < d1) { d2 = d1; d1 = d; own = h; } else if (d < d2) d2 = d;
    }
    edge = sqrt(d2) - sqrt(d1);
    return vec4(three(own * 0x9e3779b1u >> 2), sqrt(d1));
}
// What the light of the place does on a dark, wet thing: it is seen by its edges. A red
// glow from behind, a cold one from the other side and the eye above.
vec3 shine(vec3 body, vec3 n, vec3 v, vec3 at, vec3 own, vec3 other, float wet)
{
    vec3 off = eyeAt - at, l = normalize(off), r = reflect(-v, n);
    float graze = pow(1.0 - clamp(dot(n, v), 0.0, 1.0), 2.6);
    vec3 A = normalize(vec3(-0.62, 0.48, -0.62)), B = normalize(vec3(0.80, -0.12, -0.42));
    vec3 c = body * (0.10 + 0.22 * max(n.y, 0.0));
    c += own * (graze * (0.30 + 2.3 * max(dot(n, A), 0.0)) + 0.16 * pow(max(dot(n, A), 0.0), 2.0));
    c += other * (graze * 1.5 * max(dot(n, B), 0.0) + 0.14 * pow(max(dot(n, B), 0.0), 2.0));
    c += violet() * (0.20 + 0.4 * kick) * max(dot(n, l), 0.0);
    c += (mix(violet(), vec3(1.0), 0.35) * pow(max(dot(r, l), 0.0), 18.0) * 1.5 + own * pow(max(dot(r, A), 0.0), 12.0) * 1.3 + other * pow(max(dot(r, B), 0.0), 12.0) * 1.3) * wet;
    // In a light theme things are of pale clay, colored by the same lamps.
    vec3 clay = mix(mix(sky.rgb, ink.rgb, 0.06), own, 0.34) * (0.50 + 0.38 * max(dot(n, l), 0.0) + 0.20 * max(n.y, 0.0));
    clay = mix(clay, own, clamp(graze * 0.75 + 0.25 * max(dot(n, A), 0.0), 0.0, 0.8));
    clay = mix(clay, other, 0.55 * pow(max(dot(n, B), 0.0), 1.5));
    return mix(c, clay, light);
}
// The wave of light that leaves the eye.
float struck(vec3 at) { float f = (distance(at, eyeAt) - wave * 190.0) * 0.045; return exp(-f * f) * exp(-wave * 0.55); }
// Far things go into the sky that is behind them, and wholly by `reach`: past it they come and go.
vec3 aired(vec3 c, vec3 at, vec4 seen, float reach)
{
    vec2 q = seen.xy / seen.w * 0.5 + 0.5;
    vec3 far = texture(picture, vec2(q.x, 1.0 - q.y)).rgb;
    float d = distance(at, CAMERA_POSITION);
    return mix(c, far * far, max(1.0 - exp(-pow(d / 300.0, 1.7)), smoothstep(reach - 90.0, reach, d)));
}

void MAIN()
{
    float id = floor(trait.x + 0.5), kind = floor(trait.y + 0.5), rich = trait.w;
    vec3 v = normalize(CAMERA_POSITION - world), n = normalize(normal_);
    float far = distance(CAMERA_POSITION, world), h1 = hash(vec2(id, 61.0)), h2 = hash(vec2(id, 62.0));
    vec3 own = hue_(pick(h1)), other = hue_(pick(h1) + (h2 < 0.6 ? 2.0 : 1.0));
    vec3 c;
    if (kind > 2.5) {
        n = normalize(cross(dFdx(world), dFdy(world)));
        if (dot(n, v) < 0.0) n = -n;
        c = shine(vec3(0.05) + own * 0.06, n, v, world, own, other, 0.8);
    } else if (kind > 1.5) {
        // A bead: a skin with light in it.
        float in_ = max(dot(n, v), 0.0), loud = heard(h2), e;
        vec4 grain = cells(body * 2.4 / max(trait.z * 0.5, 0.5), e);
        c = shine(own * 0.05, n, v, world, own, other, 1.0) + own * pow(in_, 3.0) * (0.10 + 1.3 * loud) * (0.4 + 0.6 * grain.x) * mix(1.0, 0.3, light);
        c += mix(own, vec3(1.0), 0.3) * pow(in_, 14.0) * (0.10 + 1.2 * loud) * (1.0 - light);
    } else {
        bool lantern = kind > 0.5;
        // Only a lantern has an inside to see.
        if (!lantern && !gl_FrontFacing) discard;
        float e1, e2, fine = 1.0 - smoothstep(60.0, 190.0, far);
        vec4 plate = cells(body * (lantern ? 0.95 : 0.36) + (body.zxy - 0.5) * 0.02, e1);
        vec4 flake = fine > 0.0 ? cells(body * (lantern ? 2.4 : 2.1), e2) : vec4(0.5);
        if (fine <= 0.0) e2 = 1.0;
        bool inside = dot(n, v) < 0.0;
        if (lantern && !inside && plate.w < 0.36) discard;
        if (lantern && inside) {
            // What burns in it.
            vec3 hot = hue_(pick(plate.x) + 1.0);
            c = mix(hot, own, 0.35) * (0.35 + 0.75 * plate.y + 1.6 * heard(plate.z)) * mix(1.0, 0.75, light);
        } else {
            vec3 tilt = normalize(n + (plate.xyz - 0.5) * 0.45 + (flake.xyz - 0.5) * 0.80 * fine);
            // Scales of another color among its own.
            vec3 odd = flake.y > 0.80 ? hue_(pick(flake.z) + 2.0) : other;
            float crack = smoothstep(0.0, 0.14, e1) * mix(1.0, smoothstep(0.0, 0.20, e2), 0.7 * fine);
            // The edge of a world glows as a whole, scales or not: that is what makes it round.
            float edge = pow(1.0 - clamp(dot(n, v), 0.0, 1.0), 3.0);
            c = shine(vec3(0.03) + own * 0.04, tilt, v, world, own, odd, 0.15 + 0.75 * flake.x * flake.x) * mix(mix(0.18, 0.62, light), 1.0, crack);
            c += own * edge * (0.25 + 1.5 * max(dot(n, normalize(vec3(-0.62, 0.48, -0.62))), 0.0)) * (0.6 + 0.8 * kick) * (1.0 - light);
            // Embers in the deep cracks, where the crust is rich.
            float ember = (1.0 - smoothstep(0.0, 0.10, e1)) * rich;
            c += hue_(pick(h1) + 5.4) * ember * (0.30 + 1.5 * heard(plate.y)) * mix(0.9, 0.35, light);
            float dot_ = smoothstep(0.24, 0.05, flake.w) * step(0.86, flake.z) * fine;
            c += mix(odd, vec3(1.0), 0.15) * dot_ * (0.35 + 1.6 * heard(flake.x)) * mix(1.0, 0.3, light);
        }
    }
    c = aired(c, world, seen, kind > 2.5 || (kind > 1.5 && id > 399.5) ? 372.0 : 470.0);
    c += violet() * struck(world) * (0.35 + 0.65 * max(dot(n, normalize(eyeAt - world)), 0.0)) * mix(1.5, 0.4, light);
    FRAGCOLOR = vec4(c, 1.0);
}
