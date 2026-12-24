VARYING vec3 dir;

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
float noise(vec3 p)
{
    vec3 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float n[8];
    for (int k = 0; k < 8; ++k) n[k] = float(at3(i + vec3(float(k & 1), float((k >> 1) & 1), float(k >> 2))) >> 8) / 16777216.0;
    return mix(mix(mix(n[0], n[1], f.x), mix(n[2], n[3], f.x), f.y), mix(mix(n[4], n[5], f.x), mix(n[6], n[7], f.x), f.y), f.z);
}
float fbm(vec3 p) { return noise(p) * 0.53 + noise(p * 2.07) * 0.28 + noise(p * 4.1) * 0.14 + noise(p * 8.3) * 0.05; }

void MAIN()
{
    vec3 d = normalize(dir);
    // A closed path, whole again wherever the clock starts over.
    float around = time * 0.008;
    vec3 drift = vec3(sin(around), 0.6 * sin(around * 2.0 + 1.0), cos(around)) * 3.0;
    float warp = fbm(d * 1.9 + drift), cloud = fbm(d * 2.7 + warp * 2.6 + drift.zxy);
    float bank = smoothstep(0.36, 0.72, cloud);
    // Curtains: folds that hang from above and get lost below.
    float az = atan(d.x, -d.z), folds = noise(vec3(az * 34.0 + warp * 5.0, d.y * 1.3, 4.0)) * 0.6 + noise(vec3(az * 80.0 + warp * 9.0, d.y * 2.0, 9.0)) * 0.4;
    float curtain = pow(folds, 2.6) * smoothstep(-0.25, 0.35, d.y) * smoothstep(0.30, 0.62, fbm(vec3(az * 1.6, d.y * 0.8, 2.0) + drift));
    float vein = pow(1.0 - abs(noise(d * 5.0 - warp * 5.0) * 2.0 - 1.0), 9.0);
    // Each side has its color.
    float left = smoothstep(0.25, -0.75, d.x + (warp - 0.5) * 1.3), right = smoothstep(0.15, 0.85, d.x + (warp - 0.5) * 1.6), high = pow(max(dot(d, normalize(eyeAt)), 0.0), 7.0);
    vec3 hue = mix(hue_(1.45), hue_(0.0), left);
    hue = mix(hue, hue_(2.0), right * 0.85);
    hue = mix(hue, hue_(4.0), smoothstep(0.56, 0.70, noise(d * 2.3 + 7.0 + drift * 0.3)) * 0.8);
    hue = mix(hue, violet(), clamp(high * 1.2, 0.0, 0.9));
    float lit = 0.20 + 0.75 * high * (0.8 + 0.7 * kick) + 0.30 * left + 0.12 * energy;
    vec3 col = sky.rgb * 0.16 + hue * lit * (0.06 + 0.85 * bank * bank + 1.1 * curtain) + hue * vein * bank * (0.10 + 0.5 * bass) + hue * exp(-abs(d.y + 0.10) * 7.0) * 0.16;
    vec3 paper = mix(sky.rgb, mix(sky.rgb, hue, 0.62), clamp(lit * 0.5 + 0.55 * bank * bank + curtain * 0.8, 0.0, 0.85));
    // It is kept in eight bits: without grain the dark would show steps.
    float grain = (hash(gl_FragCoord.xy) - 0.5) / 255.0;
    FRAGCOLOR = vec4(sqrt(clamp(mix(col, paper, light), 0.0, 1.0)) + grain, 1.0);
}
