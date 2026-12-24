VARYING vec3 world;
VARYING vec3 normal_;
VARYING vec2 spot;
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
// Far things go into the sky that is behind them.
vec3 aired(vec3 c, vec3 at, vec4 seen)
{
    vec2 q = seen.xy / seen.w * 0.5 + 0.5;
    vec3 far = texture(picture, vec2(q.x, 1.0 - q.y)).rgb;
    float d = distance(at, CAMERA_POSITION);
    return mix(c, far * far, 1.0 - exp(-pow(d / 300.0, 1.7)));
}

void MAIN()
{
    vec3 v = normalize(CAMERA_POSITION - world), n = normalize(normal_);
    float far = distance(CAMERA_POSITION, world), fine = 1.0 - smoothstep(35.0, 120.0, far), e1, e2 = 1.0;
    // The place itself, not where it is on the way, so the crust stays put as one goes over it.
    vec3 p = vec3(spot.x, 0.0, spot.y);
    float bent = sin(p.x * 0.7 + sin(p.z * 0.2454369) * 2.0) * 0.45;
    vec4 plate = cells(vec3(p.x * 0.62, 0.5, p.z * 0.625) + vec3(bent, 0.0, bent * 0.7), e1);
    vec4 flake = fine > 0.0 ? cells(p * 3.0 + vec3(0.0, 7.5, 0.0), e2) : vec4(0.5);
    vec3 tilt = normalize(n + (plate.xyz - 0.5) * 0.55 + (flake.xyz - 0.5) * 0.9 * fine);
    // Lap-long waves: here it is wet and bright, there nearly black.
    float patch_ = 0.5 + 0.5 * sin(spot.x * 0.045 + sin(spot.y * 0.0327249) * 2.2) * sin(spot.y * 0.0613592 + spot.x * 0.03);
    vec3 own = hue_(pick(plate.x * 0.55) + 1.5 * smoothstep(0.55, 0.95, patch_)), other = hue_(pick(flake.y) + 2.0);
    float crack = smoothstep(0.0, 0.13, e1) * mix(1.0, smoothstep(0.0, 0.2, e2), 0.65 * fine);
    vec3 c = shine(vec3(0.035) + own * 0.03, tilt, v, world, own, other, 0.10 + 1.3 * flake.x * flake.x * flake.x) * mix(mix(0.15, 0.62, light), 1.0, crack) * mix((0.22 + 0.75 * plate.y * plate.y) * mix(0.45, 1.25, patch_), 1.0, light);
    float loud = heard(plate.y);
    c += hue_(5.4) * (1.0 - smoothstep(0.0, 0.07, e1)) * step(0.55, plate.z) * (0.18 + 1.6 * loud) * mix(0.8, 0.35, light);
    c += mix(other, vec3(1.0), 0.2) * smoothstep(0.26, 0.05, flake.w) * step(0.88, flake.z) * fine * (0.5 + 2.0 * heard(flake.x)) * mix(1.0, 0.3, light);
    c = aired(c, world, seen);
    c += violet() * struck(world) * mix(1.1, 0.35, light);
    FRAGCOLOR = vec4(c, 1.0);
}
