VARYING vec3 world;
VARYING vec3 turned;
VARYING vec3 own;
VARYING vec2 along;

// Whole numbers: a hash made of sines differs from pixel to pixel on Apple GPUs.
uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash2(vec2 p) { ivec2 i = ivec2(floor(p * 64.0 + 0.5)); return float(scramble(uint(i.x) + scramble(uint(i.y) + 0x3c6ef372u)) >> 8) / 16777216.0; }
float noise(vec2 p)
{
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash2(i), hash2(i + vec2(1, 0)), f.x), mix(hash2(i + vec2(0, 1)), hash2(i + vec2(1, 1)), f.x), f.y);
}

// Light through ripples: a net of bright lines.
float net(vec2 p)
{
    p = mod(p, 6.2832) - 250.0;
    vec2 i = p;
    float c = 1.0;
    for (int n = 0; n < 4; ++n) {
        float t = time * 0.6 * (1.0 - 3.5 / float(n + 1));
        i = p + vec2(cos(t - i.x) + sin(t + i.y), sin(t - i.y) + cos(t + i.x));
        c += 1.0 / length(vec2(p.x / (sin(i.x + t) / 0.005), p.y / (cos(i.y + t) / 0.005)));
    }
    return min(pow(abs(1.17 - pow(c / 4.0, 1.4)), 8.0), 1.5);
}
// What falls on a point that faces up this much, 0..1.
vec3 lamp(vec3 p, float up)
{
    vec3 tint = mix(mix(hueC.rgb, vec3(1.0), 0.80), vec3(1.0), light);
    float deep = clamp((p.y + 11.0) / 22.0, 0.0, 1.0);
    return tint * (mix(0.80, 1.25, deep) * mix(0.62, 1.0, up) + net(p.xz * 0.20 + p.y * 0.06) * up * mix(1.0, 0.32, light))
        * mix(1.55, 1.04, light) * (1.0 + (kick * 0.28 + bass * 0.18) * mix(1.0, 0.3, light));
}
// Open water in a direction.
vec3 open_(vec3 d)
{
    float up = clamp(d.y * 1.5 + 0.52, 0.0, 1.0);
    float sun = exp(-dot(d.xy - vec2(0.10, 0.30), d.xy - vec2(0.10, 0.30)) * 5.0);
    vec3 dark = mix(mix(sky.rgb, hueA.rgb, 0.22) * 0.92, mix(sky.rgb, hueC.rgb, 0.70), up * up) + mix(hueC.rgb, vec3(1.0), 0.25) * sun * 0.42;
    vec3 pale = mix(mix(sky.rgb, hueC.rgb, 0.46), mix(sky.rgb, hueC.rgb, 0.16), up) + sun * 0.05;
    return mix(dark, pale, light);
}
vec3 through(vec3 c, vec3 p)
{
    vec3 d = p - CAMERA_POSITION;
    float far = length(d);
    return mix(c, open_(d / far), 1.0 - exp(-max(far - 17.0, 0.0) * mix(0.015, 0.014, light)));
}

// How loud the music is at t, from its lowest band (0) to its highest (1).
float heard(float t)
{
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i / 4][i % 4], spectrum[j / 4][j % 4], b - float(i));
}

void MAIN()
{
    vec3 n = normalize(turned), toEye = normalize(CAMERA_POSITION - world);
    if (kind == 1) {
        n = normalize(cross(dFdx(world), dFdy(world)));
        if (dot(n, toEye) < 0.0) n = -n;
        n = normalize(mix(n, normalize(turned), 0.35));
    }
    vec3 q = kind == 2 ? own : world;
    float rough = noise(q.xy * 2.2 + q.z * 1.3) * 0.6 + noise(q.xy * 7.0 - q.z * 4.0) * 0.4;
    vec3 stone = mix(sky.rgb, ink.rgb, mix(0.42, 0.34, light)), moss = mix(hueE.rgb, hueD.rgb, 0.22) * (0.55 + 0.6 * noise(q.xz * 11.0 + q.y * 9.0));
    vec3 col, glow = vec3(0.0);
    float mossy;
    if (kind == 0) {
        // Bogwood.
        col = mix(mix(sky.rgb * 0.7, hueD.rgb, 0.30), mix(hueF.rgb, hueD.rgb, 0.5), 0.22) * (0.55 + 0.7 * noise(vec2(along.y * 1.3, own.x * 3.0 + own.z * 4.0)));
        col = mix(col, col * 1.6, light * 0.3);
        mossy = smoothstep(0.35, 0.9, n.y + (rough - 0.5) * 1.3) * 0.75;
    } else if (kind == 1) {
        col = mix(stone, hueA.rgb, 0.10) * (0.55 + 0.75 * rough);
        mossy = smoothstep(0.45, 0.95, n.y + (rough - 0.5) * 1.2) * 0.85;
    } else {
        // The mark: pale stone that has stood here for years, lit from its own grooves.
        float front = smoothstep(0.35, 0.05, along.y);
        col = mix(stone, mix(ink.rgb, hueA.rgb, 0.45), mix(0.62, 0.55, light) * front + 0.10) * (0.74 + 0.40 * rough);
        float edge = smoothstep(0.10, 0.5, along.y) * smoothstep(0.95, 0.5, along.y);
        glow = mix(hueA.rgb, hueC.rgb, 0.5 + 0.5 * sin(along.x * 12.0 + time * 0.8)) * edge * (0.30 + 0.9 * heard(own.y / 15.0 + 0.5) + 0.3 * kick) * mix(1.0, 0.2, light);
        mossy = smoothstep(0.55, 0.95, n.y + (rough - 0.5) * 0.7) + smoothstep(0.62, 0.80, rough + 0.18 * smoothstep(-2.0, -7.5, own.y)) * front * 0.75;
        mossy = min(mossy, 1.0);
    }
    float wrap = 0.42 + 0.40 * max(n.y, 0.0) + 0.36 * max(dot(n, normalize(vec3(-0.35, 0.45, 0.8))), 0.0);
    col = mix(col, moss, mossy) * lamp(world, 0.30 + 0.7 * max(n.y, 0.0)) * wrap * 1.25 + glow;
    // Light on wet stone.
    col += mix(hueC.rgb, vec3(1.0), 0.5) * pow(1.0 - max(dot(n, toEye), 0.0), 3.0) * 0.14 * mix(1.0, 0.3, light);
    FRAGCOLOR = vec4(through(col, world), 1.0);
}
