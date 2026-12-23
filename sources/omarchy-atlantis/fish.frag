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

// How loud the music is at t, from its lowest band (0) to its highest (1).
float heard(float t)
{
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i / 4][i % 4], spectrum[j / 4][j % 4], b - float(i));
}

// Shared by every shader of this scene. The sea along a look, brightest above
// and behind the temple.
vec3 sea(vec3 d)
{
    float up = smoothstep(-0.35, 0.85, d.y);
    vec3 dark = mix(mix(sky.rgb, hueA.rgb, 0.10) * 0.55, mix(sky.rgb, hueC.rgb, 0.50), up * up);
    dark += mix(hueC.rgb, hueA.rgb, 0.35) * exp(-dot(d.xy - vec2(0.0, 0.16), (d.xy - vec2(0.0, 0.16)) * vec2(2.2, 5.0))) * 0.30 * step(d.z, 0.0);
    vec3 pale = mix(mix(sky.rgb, hueC.rgb, 0.52), mix(sky.rgb, hueC.rgb, 0.12), smoothstep(-0.3, 0.7, d.y));
    return mix(dark, pale, light);
}
vec3 sink(vec3 c, vec3 p)
{
    vec3 v = p - CAMERA_POSITION;
    float far = length(v);
    return mix(c, sea(v / far), 1.0 - exp(-far * far * mix(0.000050, 0.000040, light)));
}
float net(vec2 p)
{
    p = mod(p, 6.2832) - 250.0;
    vec2 i = p;
    float c = 1.0;
    for (int n = 0; n < 4; ++n) {
        float t = time * 0.55 * (1.0 - 3.5 / float(n + 1));
        i = p + vec2(cos(t - i.x) + sin(t + i.y), sin(t - i.y) + cos(t + i.x));
        c += 1.0 / length(vec2(p.x / (sin(i.x + t) / 0.005), p.y / (cos(i.y + t) / 0.005)));
    }
    return min(pow(abs(1.17 - pow(c / 4.0, 1.4)), 8.0), 1.6);
}
// Everything that lights a point: the day far above, the relic between the
// columns, the lantern that follows the hand, and the ring a click sends out.
vec3 day(vec3 p, vec3 n)
{
    return mix(mix(hueC.rgb, vec3(1.0), 0.45), vec3(1.0), light) * (0.34 + 0.46 * max(n.y * 0.8 + n.z * 0.2 - n.x * 0.35, 0.0)
        + net(p.xz * 0.075 + p.y * vec2(0.05, 0.03)) * (0.15 + max(n.y, 0.0)) * 0.55) * mix(0.95, 1.12, light);
}
vec3 relic(vec3 p, vec3 n)
{
    vec3 to = vec3(0.0, 21.0, -13.0) - p;
    float d2 = dot(to, to);
    return mix(hueA.rgb, hueC.rgb, 0.25) * max(dot(n, to / sqrt(d2)) * 0.75 + 0.25, 0.0) / (1.0 + d2 * 0.0022) * beat * mix(1.15, 0.22, light);
}
vec3 lantern(vec3 p, vec3 n)
{
    vec3 to = lamp - p;
    float d2 = dot(to, to);
    return mix(hueD.rgb, vec3(1.0), 0.25) * max(dot(n, to / sqrt(d2)) * 0.8 + 0.2, 0.0) / (1.0 + d2 * 0.010) * mix(3.4, 0.8, light);
}
vec3 pulse(vec3 p)
{
    if (age > 20.0) return vec3(0.0);
    float r = distance(p, from) - age * 46.0;
    if (r > 18.0 || r < -140.0) return vec3(0.0);
    return mix(hueC.rgb, hueA.rgb, 0.4) * (exp(-r * r * 0.03) + 0.25 * exp(min(r, 0.0) * 0.08) * step(r, 0.0)) * exp(-age * 0.6) * mix(1.0, 0.5, light);
}

void MAIN()
{
    vec3 n = normalize(turned), toEye = normalize(CAMERA_POSITION - world);
    if (dot(n, toEye) < 0.0) n = -n;
    vec3 pale = mix(ink.rgb, vec3(1.0), 0.35), deep = mix(sky.rgb * 0.5 + hueA.rgb * 0.10, mix(ink.rgb, hueA.rgb, 0.35), light);
    vec3 col, glow = vec3(0.0);
    float mirror;
    if (kind == 0) {
        // Dark above, a line of light, and flanks like mirrors.
        float flank = smoothstep(0.16, -0.02, own.y);
        col = mix(mix(deep, hueC.rgb, 0.22), pale * mix(0.75, 0.9, light), flank);
        float line = smoothstep(0.05, 0.02, abs(own.y - 0.09)) * step(own.x, 0.7);
        glow = mix(hueC.rgb, hueD.rgb, step(0.8, self.x)) * line * (0.35 + 1.3 * heard(self.x) + self.y * 0.7) * mix(1.0, 0.1, light);
        col = mix(col, vec3(0.02), smoothstep(0.085, 0.07, length(own.xy - vec2(0.74, 0.03))) * step(part.y, 0.5));
        mirror = flank;
    } else {
        // Ink on its back, chalk below, with its own pattern of spots.
        float below = step(own.y, 0.0) * step(part.y, 0.5);
        float spots = smoothstep(0.60, 0.72, noise(own.xz * 5.0 + self.x * 40.0));
        float shoulder = smoothstep(0.18, 0.05, abs(own.x - 0.35 + abs(own.z) * 0.45)) * smoothstep(0.75, 0.2, abs(own.z));
        col = mix(mix(deep * 0.8, pale * 0.7, shoulder * 0.5), mix(pale * 0.75, deep, spots * smoothstep(0.1, -0.4, own.x)), below);
        glow = hueA.rgb * smoothstep(0.06, 0.0, abs(abs(own.z) - 0.30 - 0.3 * abs(own.x))) * bass * 0.5 * (1.0 - light);
        mirror = 0.25;
    }
    vec3 lit = day(world, n) * 1.45 + relic(world, n) * 1.7 + lantern(world, n) * 1.2;
    // They flash as they roll through the light.
    vec3 r = reflect(-toEye, n);
    float flash = pow(max(dot(r, normalize(vec3(-0.35, 0.85, 0.35))), 0.0), 10.0);
    float spark = pow(max(dot(r, normalize(lamp - world)), 0.0), 14.0) / (1.0 + dot(lamp - world, lamp - world) * 0.004);
    col = col * lit + glow + mirror * (mix(hueC.rgb, vec3(1.0), 0.6) * flash * 0.75 + mix(hueD.rgb, vec3(1.0), 0.4) * spark * 1.1) * mix(1.0, 0.4, light);
    FRAGCOLOR = vec4(sink(col + pulse(world) * 0.6, world), 1.0);
}
