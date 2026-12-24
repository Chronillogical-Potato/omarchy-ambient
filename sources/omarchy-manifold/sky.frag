VARYING vec3 dir;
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
uint at3(vec3 p) { ivec3 i = ivec3(floor(p + 0.5)); return scramble(uint(i.x) * 0x9e3779b1u + uint(i.y) * 0x85ebca77u + uint(i.z) * 0xc2b2ae3du + 0x3c6ef372u); }
float noise(vec3 p)
{
    vec3 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float n[8];
    for (int k = 0; k < 8; ++k) n[k] = float(at3(i + vec3(float(k & 1), float((k >> 1) & 1), float(k >> 2))) >> 8) / 16777216.0;
    return mix(mix(mix(n[0], n[1], f.x), mix(n[2], n[3], f.x), f.y), mix(mix(n[4], n[5], f.x), mix(n[6], n[7], f.x), f.y), f.z);
}
float fbm(vec3 p) { return noise(p) * 0.52 + noise(p * 2.03) * 0.27 + noise(p * 4.1) * 0.14 + noise(p * 8.2) * 0.07; }
// The sky is on the same sphere of four dimensions, so it turns inside out with the rest.
void MAIN()
{
    vec3 d = normalize(dir);
    if (!belongs(CAMERA_POSITION + d, true)) discard;
    vec4 q = turn * vec4(d * 0.80, 0.60);
    vec3 p = q.xyz + q.w * vec3(0.7, -0.4, 0.5);
    float warp = fbm(p * 1.5 + 3.0), field, edge = 0.0, tone;
    if (air < 0.5) {            // Clouds of color that run into each other.
        field = fbm(p * 1.3 + warp * 2.6); tone = smoothstep(0.30, 0.68, field); edge = pow(1.0 - abs(noise(p * 3.0 + warp * 4.0) * 2.0 - 1.0), 8.0) * tone;
        field = field * 9.0 + warp * 3.0;
    } else if (air < 1.5) {     // Layers cut out of paper, one behind the other.
        field = (fbm(p * 1.1 + warp * 0.9) - 0.2) * 14.0; float f = fract(field); tone = 0.35 + 0.65 * pow(f, 1.5); edge = smoothstep(0.90, 1.0, f) * 0.8; field = floor(field) * 1.0 + 0.4 * f;
    } else if (air < 2.5) {     // Glass in leads.
        vec3 g = p * 2.6 + warp * 0.8, i = floor(g - 0.5); float d1 = 9.0, d2 = 9.0; uint own = 0u;
        for (int k = 0; k < 8; ++k) { vec3 o = i + vec3(float(k & 1), float((k >> 1) & 1), float(k >> 2)); uint h = at3(o); vec3 r = o + 0.5 + (vec3(float(h & 1023u), float((h >> 10) & 1023u), float((h >> 20) & 1023u)) / 1023.0 - 0.5) * 0.7 - g; float m = dot(r, r); if (m < d1) { d2 = d1; d1 = m; own = h; } else if (m < d2) d2 = m; }
        float lead = sqrt(d2) - sqrt(d1); field = float(own >> 24) / 255.0 * 6.0; tone = smoothstep(0.0, 0.10, lead) * (0.45 + 0.55 * smoothstep(0.9, 0.1, sqrt(d1))); edge = 0.25 * smoothstep(0.35, 0.0, sqrt(d1));
    } else {                    // Waves from two poles that meet.
        float a = acos(clamp(q.x, -1.0, 1.0)), b = acos(clamp(q.y, -1.0, 1.0)), w = sin(a * 9.0 + warp * 3.0) + sin(b * 9.0 - warp * 2.0);
        tone = smoothstep(-1.6, 1.7, w); edge = pow(clamp(1.0 - abs(w) * 0.9, 0.0, 1.0), 6.0) * 0.6; field = (a + b) * 1.6 + warp * 2.0;
    }
    vec3 hue = hue_(field), other = hue_(field + 1.4);
    float power = 0.75 + 0.45 * bass + 0.15 * energy;
    vec3 col = sky.rgb * 0.10 + hue * (0.08 + 0.72 * tone * tone) * power + other * edge * (0.30 + 0.5 * kick);
    vec3 paper = mix(mix(sky.rgb, vec3(1.0), 0.3), hue, (0.16 + 0.62 * tone) * (0.85 + 0.15 * power)); paper = mix(paper, sky.rgb, edge * 0.75);
    // It is kept in eight bits: without grain the dark would show steps.
    float grain = (hash(gl_FragCoord.x + gl_FragCoord.y * 2731.0) - 0.5) / 255.0;
    FRAGCOLOR = vec4(sqrt(clamp(mix(col, paper, light), 0.0, 1.0)) + grain, 1.0);
}
