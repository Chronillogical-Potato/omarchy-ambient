VARYING vec2 spot;
VARYING vec2 trait;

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
void MAIN()
{
    float m = max(1.0 - length(spot), 0.0);
    vec3 hue = trait.x < 0.45 ? hue_(5.5) : trait.x < 0.8 ? violet() : hue_(3.0);
    FRAGCOLOR = vec4(hue * 1.9, m * m * trait.y * (1.0 - 0.3 * light) * (0.8 + 0.8 * energy));
}
