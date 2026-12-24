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
float noise(vec2 p, float lap)
{
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = mod(i.x, lap), b = mod(i.x + 1.0, lap);
    return mix(mix(hash(vec2(a, i.y)), hash(vec2(b, i.y)), f.x), mix(hash(vec2(a, i.y + 1.0)), hash(vec2(b, i.y + 1.0)), f.x), f.y);
}

// One eye, a tear in the dark with fire for lids. The mark is its pupil.
void MAIN()
{
    vec2 p = spot * vec2(1.0, 1.0) * 1.55;
    float x = abs(p.x), flicker = noise(vec2(p.x * 9.0 + 40.0, time * 0.8), 4096.0) * 0.6 + noise(vec2(p.x * 23.0 + 90.0, time * 2.0), 4096.0) * 0.4;
    // The lids.
    float lid = open * 0.40 * pow(max(1.0 - x * x, 0.0), 1.35) * (p.y > 0.0 ? 1.0 : 0.80);
    float past = abs(p.y) - lid * (0.90 + 0.22 * flicker);
    float inside = smoothstep(0.02, -0.03, past) * step(x, 1.0);
    vec2 q = p - gaze * vec2(0.20, 0.07);
    float r = length(q), a = atan(q.y, q.x) / 6.2832 + 0.5;
    float hair = noise(vec2(a * 90.0, r * 5.0 - time * 0.5), 90.0) * 0.6 + noise(vec2(a * 220.0, r * 9.0 - time), 220.0) * 0.4;
    float rim = 0.285 + 0.02 * kick;
    float iris = exp(-abs(r - rim) * (r < rim ? 30.0 : 13.0)) * (0.10 + 1.7 * hair * hair) + smoothstep(rim + 0.20, rim, r) * step(rim, r) * pow(hair, 3.0) * 1.4;
    float well = smoothstep(rim - 0.02, rim - 0.10, r);
    vec4 mark = texture(mask, clamp(q / 0.36 + 0.5, 0.0, 1.0));
    float flame = exp(-max(past, 0.0) * mix(16.0, 7.0, flicker)) * exp(-x * 1.4) * smoothstep(1.55, 0.7, length(p));
    float streak = exp(-abs(p.y) * 70.0) * exp(-x * 2.4) * smoothstep(1.5, 0.9, x) * (0.25 + 0.9 * kick);
    float fibers = noise(vec2(p.x * 14.0 + p.y * 3.0 + 60.0, p.y * 5.0 + time * 0.2), 4096.0);
    vec3 hue = violet(), hot = mix(hue, vec3(1.0), 0.62);
    float power = 0.62 + 0.55 * kick + 0.2 * energy + 0.9 * exp(-wave * 3.0);
    vec3 col = hue * flame * (0.85 + 0.7 * flicker) + hue * inside * (0.22 + 0.80 * fibers * fibers) * (1.0 - well * 0.9);
    col += (mix(hue, hot, clamp(iris, 0.0, 1.0)) * iris * 1.15) * inside;
    col += hot * mark.r * inside * 1.7 + hue * mark.g * 0.25 * inside + hot * streak * open;
    col *= power;
    // Ink for a light theme: the same eye, drawn over the sky.
    float cover = clamp(flame * 0.65 + inside * 0.45 + iris * inside * 0.6, 0.0, 0.92);
    vec3 drawn = mix(hue, ink.rgb, clamp(well * inside * 0.8 + iris * inside * 0.25, 0.0, 0.85));
    drawn = mix(drawn, sky.rgb * 1.02, mark.r * inside);
    cover = max(cover, inside * max(well, mark.r) * 0.95);
    float edge = smoothstep(1.55, 1.35, max(x, abs(p.y)));
    FRAGCOLOR = vec4(mix(col, drawn * cover, light) * edge, mix(clamp(inside * 0.75, 0.0, 1.0), cover, light) * edge);
}
