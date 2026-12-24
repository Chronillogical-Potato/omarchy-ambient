VARYING vec3 world;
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
// The skin of the new universe, seen on edge: a ring of every color it has.
void MAIN()
{
    vec3 o = CAMERA_POSITION, d = normalize(world - o); float near = length(o - d * dot(o, d)), x = near / ball - 1.0;
    float a = atan(dot(world, normalize(cross(vec3(0.0, 1.0, 0.0), o))), world.y);
    float inside = x < 0.0 ? pow(1.0 + x, 9.0) : 0.0, ring = exp(-abs(x) * 70.0), out_ = x > 0.0 ? exp(-x * 12.0) : 0.0;
    float wave = 0.7 + 0.3 * sin(a * 9.0 + time * 6.0) * sin(a * 5.0 - time * 4.0);
    vec3 hue = hue_(a * 0.95493 + x * 30.0 + time * 0.5);
    float f = (inside * 0.55 + out_ * 0.35) * wave + ring * 1.6;
    vec3 c = hue * f + vec3(1.0) * ring * 1.1;
    float veil = clamp(f, 0.0, 1.0);
    FRAGCOLOR = mix(vec4(c, veil * 0.35), vec4(mix(hue, vec3(1.0), ring * 0.6) * veil, veil), light) * smoothstep(1.5, 1.2, near / ball);
}
