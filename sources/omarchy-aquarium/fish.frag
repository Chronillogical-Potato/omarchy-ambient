VARYING vec3 own;
VARYING vec3 world;
VARYING vec3 turned;
VARYING vec4 part;
VARYING vec3 self;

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
    if (dot(n, toEye) < 0.0) n = -n;
    vec3 white = mix(ink.rgb, vec3(1.0), 0.6 + 0.35 * light), black = mix(sky.rgb * 0.18, ink.rgb * 0.7, light);
    vec3 silver = mix(white, hueC.rgb, 0.18) * 0.86, col = silver, glow = vec3(0.0);
    float x = own.x, y = own.y, facing = max(dot(n, toEye), 0.0);
    if (kind == 0) {
        // Neon tetra: a lit stripe over a red belly.
        float stripe = smoothstep(0.095, 0.050, abs(y - 0.080 - 0.03 * x)) * smoothstep(-0.80, -0.55, x);
        col = mix(mix(hueD.rgb, sky.rgb, mix(0.62, 0.0, light)) * mix(1.0, 0.5, light), silver, smoothstep(0.10, -0.16, y) * 0.8);
        vec3 belly = hueF.rgb * hueF.rgb * 1.25;
        col = mix(col, belly, smoothstep(0.04, -0.02, y) * smoothstep(0.42, 0.12, x));
        vec3 lit = mix(hueC.rgb, hueA.rgb, 0.30);
        lit = lit * lit * 1.35;
        col = mix(col, lit, stripe);
        glow = lit * stripe * (0.60 + 0.30 * facing + heard(self.x) * 1.3 + self.y * 0.8) * mix(1.0, 0.15, light);
    } else if (kind == 1) {
        // Harlequin: copper with a dark wedge.
        col = mix(mix(hueD.rgb, hueF.rgb, 0.42), silver, smoothstep(0.05, -0.32, y) * 0.7);
        float wedge = smoothstep(0.02, -0.02, abs(y + 0.01) - 0.24 * smoothstep(-0.95, 0.12, x)) * step(x, 0.12);
        col = mix(col, black, wedge * 0.92);
    } else if (kind == 2) {
        // Angelfish: silver with upright bars.
        float bar = smoothstep(0.10, 0.06, abs(x - 0.60 + 0.05 * y)) + smoothstep(0.12, 0.07, abs(x - 0.06 + 0.10 * y * y)) + smoothstep(0.10, 0.06, abs(x + 0.62));
        col = mix(silver, mix(hueD.rgb, silver, 0.4), smoothstep(0.1, 0.7, y) * 0.7);
        col = mix(col, black, min(bar, 1.0) * 0.88);
    } else if (kind == 3) {
        // Bottom dweller: speckled bronze.
        float spot = smoothstep(0.52, 0.66, noise(own.xy * vec2(9.0, 11.0) + self.x * 30.0));
        col = mix(mix(hueD.rgb, sky.rgb, 0.30), silver, smoothstep(0.0, -0.22, y));
        col = mix(col, black, spot * 0.65 * smoothstep(-0.25, -0.05, y));
    } else {
        // Ram: gold in front, blue behind, sprinkled with lights.
        col = mix(mix(hueA.rgb, hueC.rgb, 0.5), mix(hueD.rgb, hueF.rgb, 0.15), smoothstep(-0.35, 0.45, x));
        float dot_ = smoothstep(0.30, 0.16, length(fract(own.xy * vec2(9.0, 9.0) + vec2(0.0, 0.5 * step(0.5, fract(own.x * 4.5)))) - 0.5));
        glow = hueC.rgb * dot_ * smoothstep(0.35, -0.25, x) * (0.30 + heard(self.x)) * mix(1.0, 0.2, light);
        col = mix(col, black, smoothstep(0.075, 0.045, abs(x - 0.70)) * 0.85);
        col = mix(col, black, smoothstep(0.13, 0.09, length(own.xy - vec2(0.05, 0.05))) * 0.8);
    }
    vec3 lit = lamp(world, 0.45 + 0.55 * max(n.y, 0.0));
    if (part.y < 0.5) {
        col *= 0.90 + 0.14 * noise(own.xy * vec2(26.0, 30.0));
        // The gill, the eye and the light that slides along wet scales.
        col *= 1.0 - 0.30 * smoothstep(0.035, 0.0, abs(length((own.xy - vec2(0.72, 0.0)) * vec2(1.0, 0.7)) - 0.27)) * step(x, 0.62);
        float wrap = 0.50 + 0.44 * max(dot(n, normalize(vec3(-0.15, 0.9, 0.35))), 0.0) + 0.24 * facing;
        float spec = pow(max(dot(reflect(-normalize(vec3(-0.15, 0.95, 0.25)), n), toEye), 0.0), 14.0);
        col = col * lit * wrap + glow + white * spec * 0.38 + mix(hueC.rgb, vec3(1.0), 0.4) * pow(1.0 - facing, 3.0) * 0.20;
        float e = length(own.xy - vec2(0.76, eye.x)) / eye.y;
        col = mix(col, white * 1.02, smoothstep(1.08, 0.96, e));
        col = mix(col, black * 0.3, smoothstep(0.72, 0.62, e));
        col = mix(col, vec3(1.25), smoothstep(0.30, 0.18, length(own.xy - vec2(0.775, eye.x + 0.018)) / eye.y));
    } else {
        // Fins: thin sheets with rays, lit through.
        float rays = 0.5 + 0.5 * sin(part.w * mix(54.0, 30.0, step(2.5, part.y)));
        vec3 sheet = kind == 0 ? mix(silver, hueF.rgb, 0.45) : kind == 1 ? mix(hueF.rgb, hueD.rgb, 0.35) : kind == 2 ? mix(silver, black, 0.30 * step(0.55, fract(part.z * 2.6))) : kind == 3 ? mix(silver, hueD.rgb, 0.4) : mix(hueD.rgb, hueF.rgb, part.z * 0.8);
        col = sheet * (0.62 + 0.38 * rays) * lit * (0.70 + 0.25 * part.z);
        if (part.z > 0.90 + 0.10 * rays) discard;
    }
    FRAGCOLOR = vec4(through(col, world), 1.0);
}
