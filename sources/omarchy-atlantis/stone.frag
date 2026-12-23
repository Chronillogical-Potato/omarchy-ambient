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

float noise3(vec3 p) { return 0.5 * (noise(p.xy + p.z * 1.7) + noise(p.zy - p.x * 1.3)); }

void MAIN()
{
    vec3 n = normalize(turned), toEye = normalize(CAMERA_POSITION - world);
    if (dot(n, toEye) < 0.0) n = -n;
    float rough = noise3(world * 0.8) * 0.6 + noise3(world * 2.9) * 0.4;
    n = normalize(n + (vec3(noise3(world * 1.7), noise3(world * 1.7 + 7.0), noise3(world * 1.7 + 13.0)) - 0.5) * 0.55);
    vec3 marble = mix(mix(sky.rgb, ink.rgb, 0.60), mix(sky.rgb, ink.rgb, 0.22), light) * (0.60 + 0.70 * rough);
    // Weed on whatever faces up and near the ground, rust where water ran.
    float weed = smoothstep(0.50, 0.80, noise3(world * 0.45) * 0.62 + max(n.y, 0.0) * 0.42 + 0.20 * smoothstep(14.0, 0.0, world.y));
    marble = mix(marble, mix(marble * 0.7, hueE.rgb * 0.8, mix(0.42, 0.55, light)), weed * 0.85);
    vec3 glow = vec3(0.0);
    if (kind == 1) {
        // The relic: a light runs in the groove down the middle of every stroke.
        float front = smoothstep(0.35, 0.1, along.y);
        float deep = (0.5 - texture(field, own.xy / 25.0 + 0.5).r) * 8.0;
        float vein = smoothstep(0.20, 0.30, deep) * front;
        float run = 0.55 + 0.45 * pow(0.5 + 0.5 * sin(along.x * 18.85 - time * 1.4), 3.0) + 0.9 * heard(own.y / 15.0 + 0.5);
        vec3 hue = mix(hueA.rgb, hueC.rgb, 0.5 + 0.5 * sin(along.x * 6.2832 + time * 0.3));
        marble = mix(marble, hue * 0.7, front * 0.35);
        glow = hue * (vein * mix(1.55, 0.25, light) + smoothstep(-0.15, 0.4, deep) * front * mix(0.40, 0.05, light)) * run * beat;
        marble = mix(marble, hue * 0.85, vein * light);
        FRAGCOLOR = vec4(sink(marble * (day(world, n) * 1.5 + lantern(world, n)) + glow + pulse(world), world), 1.0);
    } else {
        // Friezes: letters no one reads any more, lit by the song.
        if (along.y > 1.5) {
            // A meander, eleven cells to the unit of the band.
            vec2 g = vec2(along.x, own.y) * 2.6;
            int cx = int(mod(floor(g.x), 7.0)), cy = int(mod(floor(g.y), 7.0));
            int row = cy == 1 ? 111 : cy == 2 ? 41 : cy == 3 ? 45 : cy == 4 ? 33 : cy == 5 ? 63 : 0;
            float mark = float((row >> cx) & 1);
            glow = mix(hueA.rgb, hueC.rgb, 0.3) * mark * (0.45 + 1.1 * heard(fract(floor(g.x / 7.0) * 0.137))) * beat * mix(1.0, 0.25, light);
            marble *= 1.0 - 0.3 * mark;
        }
        vec3 lit = day(world, n) * 1.5 + relic(world, n) * 1.9 + lantern(world, n);
        lit *= 0.72 + 0.28 * smoothstep(0.0, 9.0, world.y);
        FRAGCOLOR = vec4(sink(marble * lit + glow + pulse(world) * 0.6, world), 1.0);
    }
}
