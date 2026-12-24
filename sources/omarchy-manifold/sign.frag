VARYING vec3 world;
VARYING vec3 normal_;
VARYING float tint;
VARYING vec4 seen;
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
void MAIN()
{
    if (!belongs(world, false)) discard;
    vec3 v = normalize(CAMERA_POSITION - world), n = normalize(normal_), r = reflect(-v, n); if (dot(n, v) < 0.0) n = -n;
    float face = max(dot(n, v), 0.0), lamp = pow(max(dot(r, normalize(vec3(0.4, 0.8, 0.45))), 0.0), 30.0);
    vec3 hue = hue_(tint), other = hue_(tint + 3.0);
    vec3 c = hue * (0.45 + 0.85 * face) + other * pow(1.0 - face, 2.0) * 0.8 + mix(hue, vec3(1.0), 0.6) * (0.15 + 0.7 * kick + 0.3 * energy) * face + vec3(1.0) * lamp;
    c = mix(c, mix(ink.rgb, hue, 0.35 + 0.4 * (1.0 - face)) + lamp * 0.3, light);
    vec2 q = seen.xy / seen.w * 0.5 + 0.5; vec3 far = texture(picture, vec2(q.x, 1.0 - q.y)).rgb;
    c = mix(c, far * far, 1.0 - exp(-pow(distance(CAMERA_POSITION, world) / 760.0, 2.0)));
    FRAGCOLOR = vec4(c, 1.0);
}
