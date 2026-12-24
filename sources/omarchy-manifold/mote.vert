VARYING vec3 spot;
VARYING vec3 tint;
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
// Sparks that run along circles, every one of them linked with every other.
void MAIN()
{
    float n = float(INSTANCE_INDEX), a = hash(n * 5.0 + 1.0), b = hash(n * 5.0 + 2.0), c = hash(n * 5.0 + 3.0), d = hash(n * 5.0 + 4.0);
    float eta = asin(sqrt(a)), run = time * (0.10 + 0.01 * floor(c * 9.0));
    vec4 p = turn * vec4(cos(eta) * cos(b * 6.2831853 + run), cos(eta) * sin(b * 6.2831853 + run), sin(eta) * cos(d * 6.2831853 + run), sin(eta) * sin(d * 6.2831853 + run));
    float open = 1.0 / (1.0008 - p.w); vec3 at = p.xyz * open * 100.0;
    vec3 look = CAMERA_POSITION - at; float far = length(look);
    vec3 right = normalize(cross(vec3(0.0, 1.0, 0.0), look)), up = normalize(cross(look, right));
    float loud = heard(c), size = (0.5 + 1.0 * d * d + 1.6 * loud) * open * smoothstep(20.0, 90.0, far) * smoothstep(12.0, 6.0, open);
    spot = vec3(VERTEX.xy * 0.02, (0.45 + 0.55 * sin(time * (0.5 + floor(d * 12.0) * 0.1) + n)) * (0.5 + loud));
    tint = mix(hue_(b * 6.0 + eta * 2.0), vec3(1.0), 0.35 * (1.0 - light));
    vec3 world = at + (right * spot.x + up * spot.y) * size * 2.2;
    POSITION = belongs(at, false) ? VIEWPROJECTION_MATRIX * vec4(world, 1.0) : vec4(2.0, 2.0, 2.0, 1.0);
}
