VARYING vec3 world;
VARYING vec3 turned;
VARYING vec3 own;
VARYING vec4 tone;

// Whole numbers: a hash made of sines differs from pixel to pixel on Apple GPUs.
uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash(float n) { return float(scramble(uint(int(floor(n * 256.0 + 0.5))) + 0x9e3779b9u) >> 8) / 16777216.0; }

// How loud the music is at t, from its lowest band (0) to its highest (1).
float heard(float t)
{
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i / 4][i % 4], spectrum[j / 4][j % 4], b - float(i));
}

// The dark (or bright) room around the table.
vec3 room(vec3 d)
{
    float up = clamp(d.y * 1.4 + 0.25, 0.0, 1.0);
    vec3 dark = mix(sky.rgb * 0.55 + hueA.rgb * 0.045, sky.rgb * 0.9 + hueB.rgb * 0.05, up);
    vec3 pale = mix(mix(sky.rgb, hueA.rgb, 0.10), sky.rgb, up);
    return mix(dark, pale, light);
}
// What a polished face mirrors: two long lamps over the table.
vec3 lamps(vec3 r)
{
    vec2 q = r.xz / max(r.y, 0.05);
    float a = smoothstep(0.42, 0.20, abs(q.x + 0.55)) * smoothstep(1.7, 1.0, abs(q.y)), b = smoothstep(0.30, 0.12, abs(q.x - 0.95)) * smoothstep(1.4, 0.8, abs(q.y + 0.2));
    return (mix(hueC.rgb, vec3(1.0), 0.65) * a + mix(hueB.rgb, vec3(1.0), 0.55) * b * 0.8) * step(0.0, r.y);
}
// The color of a place on the mark.
vec3 paint(vec2 p)
{
    float t = clamp((p.x + p.y) / 280.0 + 0.5, 0.0, 1.0);
    vec3 c = mix(hueA.rgb, hueB.rgb, smoothstep(0.10, 0.62, t));
    return mix(c, hueC.rgb, smoothstep(0.62, 1.0, t));
}

// The pips of half a face, in a square from -1 to 1.
float pips(vec2 p, int n)
{
    float d = 9.0;
    if (n == 1 || n == 3 || n == 5) d = min(d, length(p));
    if (n >= 2) d = min(d, min(length(p - vec2(0.52, 0.52)), length(p + vec2(0.52, 0.52))));
    if (n >= 4) d = min(d, min(length(p - vec2(-0.52, 0.52)), length(p - vec2(0.52, -0.52))));
    if (n == 6) d = min(d, min(length(p - vec2(0.0, 0.52)), length(p + vec2(0.0, 0.52))));
    return d;
}

void MAIN()
{
    vec3 n = normalize(turned), toEye = normalize(CAMERA_POSITION - world);
    if (mirrored > 0.5 && world.y > 0.0) discard;
    vec3 hue = paint(world.xz), body = mix(mix(ink.rgb, hueD.rgb, 0.12), vec3(1.0), 0.72 * light), dots = mix(sky.rgb * 0.35, mix(ink.rgb, hue, 0.35), light);
    // Ivory while it stands; it takes its color as it falls.
    body = mix(body, mix(hue, vec3(1.0), 0.06) * mix(0.92, 0.96, light), tone.x);
    dots = mix(dots, vec3(1.0), tone.x);
    float mark = 0.0;
    if (abs(own.x) > 1.0) {
        // Two halves with their pips and the line between them.
        float half_ = step(0.0, own.y), r = 0.19;
        vec2 q = vec2(own.z / 4.2, (own.y - (half_ * 2.0 - 1.0) * 3.6) / 3.9);
        int count = int(hash(floor(tone.z + 0.5) + half_ * 331.0) * 6.99);
        float d = pips(q, count), e = fwidth(d) + 1e-4;
        mark = 1.0 - smoothstep(r - e, r + e, d);
        float line = 1.0 - smoothstep(0.10, 0.10 + fwidth(own.y) * 1.5, abs(own.y));
        mark = max(mark, line * step(abs(own.z), 3.3));
        // Drilled in: their lower rim catches the light.
        body += 0.12 * (smoothstep(r + 0.10, r, d) - mark) * (1.0 - light);
    }
    vec3 col = mix(body, dots, mark);
    float key = max(dot(n, normalize(vec3(-0.45, 0.80, 0.42))), 0.0), fill = max(dot(n, normalize(vec3(0.7, 0.25, 0.3))), 0.0);
    // Less light reaches down between them.
    float deep = mix(0.45, 1.0, smoothstep(-1.0, 9.0, abs(world.y) + tone.x * 6.0));
    vec3 lit = vec3(mix(0.20, 0.42, light)) + mix(hueC.rgb, vec3(1.0), 0.75) * key * mix(0.88, 0.66, light) + mix(hueB.rgb, vec3(1.0), 0.5) * fill * mix(0.26, 0.12, light);
    col *= lit * deep;
    float edge = pow(1.0 - max(dot(n, toEye), 0.0), 4.0);
    col += lamps(reflect(-toEye, n)) * (0.10 + 0.6 * edge) * (1.0 - 0.6 * mark) * mix(1.0, 0.6, light);
    // The blow that passes, and the song in those that lie.
    vec3 burn = mix(hue, vec3(1.0), 0.35);
    col += burn * tone.y * mix(0.85, 0.20, light) * (0.35 + 0.65 * max(n.y, 0.0));
    col += hue * tone.x * (0.16 + 0.9 * heard(fract(tone.z * 0.618)) + 0.25 * kick) * mix(1.0, 0.18, light) * (0.4 + 0.6 * max(n.y, 0.0));
    col += hueA.rgb * tone.w * 0.10 * (1.0 - light);
    vec3 v = world - CAMERA_POSITION;
    float far = length(v);
    FRAGCOLOR = vec4(mix(col, room(v / far), 1.0 - exp(-far * far * 0.0000022)), 1.0);
}
