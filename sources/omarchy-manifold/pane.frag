VARYING vec3 world;
VARYING vec4 own;
VARYING vec3 place;
VARYING float open;
uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash(float n) { return float(scramble(uint(int(floor(n + 0.5))) + 0x3c6ef372u) >> 8) / 16777216.0; }
// How loud the music is at t, from its lowest band (0) to its highest (1).
float heard(float t)
{
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i / 4][i % 4], spectrum[j / 4][j % 4], b - float(i));
}
// The theme's colors in a circle, as deep as they go.
vec3 deep_(vec3 c) { float low = min(c.r, min(c.g, c.b)), high = max(c.r, max(c.g, c.b)); return mix(max(c - low * 0.80, 0.0) * high / max(high - low * 0.80, 0.05), c * 0.96, light * 0.35); }
vec3 raw(int n) { return n < 3 ? (n == 0 ? hueR.rgb : n == 1 ? hueY.rgb : hueG.rgb) : n == 3 ? hueC.rgb : n == 4 ? hueB.rgb : n == 5 ? hueM.rgb : hueR.rgb; }
vec3 hue_(float n)
{
    n = mod(n + circle, 6.0);
    int i = int(n);
    return deep_(mix(raw(i), raw(i + 1), smoothstep(0.0, 1.0, n - float(i))));
}
// Whether what is at `at` belongs to this universe. While one takes the place of another,
// the new one is what is seen through a ball that grows: inside it, and behind it.
bool belongs(vec3 at, bool endless)
{
    if (side_ > 1.5) return true;
    vec3 o = CAMERA_POSITION, d = at - o; float far = length(d); d /= far;
    float b = dot(o, d), c = dot(o, o) - ball * ball, h = b * b - c;
    bool through = c < 0.0 || (h > 0.0 && b < 0.0 && (endless || far > -b - sqrt(h)));
    return through == (side_ > 0.5);
}
// Skins between the threads: color that changes with the side they are seen from. The
// square ones have the mark in them.
void MAIN()
{
    float dist = distance(CAMERA_POSITION, world), gone = smoothstep(40.0, 130.0, dist) * smoothstep(16.0, 7.0, open);
    if (gone <= 0.0 || !belongs(world, false)) discard;
    vec3 v = normalize(CAMERA_POSITION - world), n = cross(dFdx(world), dFdy(world));
    float size = length(n); n = size > 1e-9 ? n / size : v;   // at a tip it has none
    float face = abs(dot(n, v)), id = floor(place.x + 0.5), loud = heard(hash(id + 20.0));
    float film = atan(own.y, own.x) * 0.95493 + own.w * 1.6 + own.z * 0.8 + 1.0;
    vec3 hue = hue_(film + (1.0 - face) * 2.0), other = hue_(film + 3.0);
    float edge = pow(1.0 - face, 2.0), a = 0.07 + 0.40 * edge + 0.22 * loud;
    float glyph = 0.0, halo = 0.0;
    if (marked > 0.0 && (marked > 1.5 || mod(id, 3.0) < 0.5)) {
        vec4 m = texture(mask, clamp(place.yz * 0.44 + 0.5, 0.0, 1.0));
        glyph = smoothstep(0.38, 0.62, m.r); halo = m.g * (1.0 - glyph);
    }
    vec3 c = hue * (0.55 + 0.8 * edge) + vec3(1.0) * pow(max(dot(reflect(-v, n * sign(dot(n, v) + 1e-5)), normalize(vec3(0.4, 0.8, 0.45))), 0.0), 30.0) * 0.7;
    vec3 lit = mix(hue_(film + 1.5), vec3(1.0), 0.16) * (1.15 + 1.0 * kick + loud);
    c = mix(c, lit, glyph) + lit * halo * 0.25; a = mix(a, 0.80, glyph) + halo * 0.12;
    vec3 paper = mix(hue, ink.rgb, glyph * 0.85); float b = mix(0.22 + 0.45 * edge + 0.2 * loud, 0.92, glyph);
    a = mix(a, b, light) * gone;
    FRAGCOLOR = vec4(mix(c, paper, light) * a, a);
}
