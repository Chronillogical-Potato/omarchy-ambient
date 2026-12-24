VARYING vec2 spot;

// How loud the music is at t, from its lowest band (0) to its highest (1).
float heard(float t)
{
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i / 4][i % 4], spectrum[j / 4][j % 4], b - float(i));
}
// The theme's colors in a circle, as deep as they go.
vec3 deep_(vec3 c) { float low = min(c.r, min(c.g, c.b)), high = max(c.r, max(c.g, c.b)); return mix(max(c - low * 0.80, 0.0) * high / max(high - low * 0.80, 0.05), c * 0.96, light * 0.35); }
vec3 hue_(int n)
{
    vec3 all[6] = vec3[6](hueR.rgb, hueY.rgb, hueG.rgb, hueC.rgb, hueB.rgb, hueM.rgb);
    vec3 c = deep_(all[(n + int(first + 0.5)) % 6]); float high = max(c.r, max(c.g, c.b)), gray_ = 1.0 - smoothstep(0.02, 0.20, high - min(c.r, min(c.g, c.b)));
    return mix(c, mix(c / max(high, 0.5), sky.rgb, 0.12 + 0.45 * gray_), light);
}
uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash(int k, int n) { return float(scramble(uint(k % 768) * 8u + uint(n) + 0x3c6ef372u) >> 8) / 16777216.0; }
vec2 turned(vec2 p, float a) { float c = cos(a), s = sin(a); return vec2(c * p.x - s * p.y, s * p.x + c * p.y); }
float box(vec2 p, float h) { vec2 q = abs(p) - h; return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0); }

// The way down is not straight.
vec2 way(float z) { float a = z * 0.0981748; return vec2(1.3 * sin(a * 3.0) + 0.7 * sin(a * 7.0 + 1.0), 0.9 * sin(a * 4.0 + 2.0) + 0.5 * sin(a * 9.0)); }

// How far p is into the paper of sheet k; below 0 it is cut out. Time is the fourth
// dimension the cut moves along.
float paper(int k, vec2 p)
{
    float a = hash(k, 0), b = hash(k, 1), w = time * 0.35 + a * 40.0, loud = heard(a), f; vec2 q = turned(p, a * 6.2831853);
    if (cut_ < 0.5) {               // Coasts.
        float n = sin(q.x * 1.9 + w) * cos(q.y * 1.7 - w * 0.7) + 0.55 * sin(q.x * 3.7 - q.y * 2.3 + w * 1.1) + 0.30 * sin(q.y * 6.1 + q.x * 3.1 - w * 1.3);
        f = min((length(p) - 0.72 - 0.10 * loud) + 0.20 * n, 0.33 * (n + 0.55 - 0.35 * loud));
    } else if (cut_ < 1.5) {        // Squares in squares, each turned a little more.
        q = turned(p, float(k % 768) * 0.3926991 + 0.12 * sin(w)); f = box(q, 0.66 + 0.10 * loud) - 0.02;
        vec2 g = abs(q) - 1.72; f = min(f, box(g, 0.42 + 0.12 * sin(w + b * 6.0)) - 0.02); g = vec2(max(abs(q.x), abs(q.y)), min(abs(q.x), abs(q.y))) - vec2(1.62, 0.0); f = min(f, box(g, 0.40 + 0.10 * sin(w * 0.8)) - 0.02);
    } else if (cut_ < 2.5) {        // Flowers.
        float n = 5.0 + floor(b * 5.0), r = length(p), t = atan(q.y, q.x) + 0.15 * sin(w), c = cos(t * n);
        f = (r - 0.78 - 0.17 * c - 0.10 * loud) * 0.75; float s = 6.2831853 / n, m = mod(t + s * 0.5 + s * 0.5, s) - s * 0.5; vec2 o = r * vec2(cos(m), sin(m));
        f = min(f, length((o - vec2(1.42, 0.0)) * vec2(0.8, 1.15)) - 0.26 - 0.05 * sin(w + r)); m = mod(t + s * 0.5, s) - s * 0.5; o = r * vec2(cos(m), sin(m)); f = min(f, length((o - vec2(2.25, 0.0)) * vec2(0.7, 1.0)) - 0.46 - 0.08 * loud);
    } else if (cut_ < 3.5) {        // Waves.
        float y = q.y + 0.30 * sin(q.x * 1.6 + w) + 0.12 * sin(q.x * 3.9 - w * 1.4), s = abs(fract(y * 0.62 + b) - 0.5) / 0.62;
        f = min((length(p * vec2(0.85, 1.0)) - 0.68 - 0.1 * loud) * 0.8, (s - 0.30 - 0.12 * sin(q.x * 0.9 + w * 0.8) - 0.08 * loud) * 0.75);
    } else if (cut_ < 4.5) {        // Honeycomb, with cells that open and close.
        vec2 g = q * 1.05, h = vec2(1.0, 1.7320508), u = mod(g, h) - h * 0.5, v = mod(g - h * 0.5, h) - h * 0.5, c = dot(u, u) < dot(v, v) ? u : v, id = g - c; c = abs(c);
        float d = max(dot(c, vec2(0.5, 0.8660254)), c.x); f = (d - 0.37 - 0.09 * sin(id.x * 2.1 + id.y * 1.3 + w)) / 1.05;
        c = abs(turned(p, 0.2618 * float(k & 3))); f = min(f, max(dot(c, vec2(0.5, 0.8660254)), c.x) - 0.70 - 0.08 * loud);
    } else {                        // Splinters.
        float n = 3.0 + floor(b * 4.0), s = 6.2831853 / n, t = atan(q.y, q.x) + 0.2 * sin(w * 0.6), r = length(p), m = abs(mod(t, s) - s * 0.5); vec2 o = r * vec2(cos(m), sin(m));
        f = dot(o, normalize(vec2(1.0, 0.85))) - 0.72 - 0.08 * loud; f = min(f, max(abs(dot(o - vec2(1.70, 0.0), normalize(vec2(1.0, 1.6)))) , abs(dot(o - vec2(1.70, 0.0), normalize(vec2(1.0, -0.7))))) - 0.32 - 0.07 * sin(w));
        f = min(f, abs(dot(o - vec2(2.9, 0.5), normalize(vec2(0.6, 1.0)))) - 0.22);
    }
    return f;
}
// Every third sheet has the mark in its window.
float mark(int k, vec2 p)
{
    if ((k % 768) % 3 != 1) return -1.0;
    float s = 0.60; p = turned(p, 0.25 * sin(time * 0.3 + float(k % 768))); float o = max(abs(p.x), abs(p.y)) - s * 1.25; if (o > 0.0) return -o - 0.04;
    return (0.5 - texture(outline, vec2(p.x, -p.y) / (s * 3.3333333) + 0.5).r) * 8.0 * s / 7.5;
}

const float FIELD = 0.56;

void MAIN()
{
    vec3 c = vec3(0.0); float left = 1.0; vec2 here = way(fall), L = normalize(vec2(-0.55, 0.83)); int k0 = int(ceil(fall + 0.04));
    vec2 ray = spot * FIELD + lean * 0.30; ray = turned(ray, roll);
    for (int i = 0; i < 11; ++i) {
        int k = k0 + i;
        if (side_ > 0.5 ? float(k) < border : float(k) >= border) continue;
        float z = float(k) - fall; vec2 to = here - way(float(k)); to *= smoothstep(0.0, 2.5, z) * 0.28;
        vec2 p = ray * z + to; float px = grain * FIELD * z, near = smoothstep(0.04, 0.24, z), a = hash(k, 2);
        float f = paper(k, p), m = mark(k, p), e = max(px, 0.004); vec2 g = vec2(paper(k, p + vec2(e, 0.0)) - f, paper(k, p + vec2(0.0, e)) - f) / e; float steep = max(length(g), 0.25);
        f /= steep; vec2 out_ = g / max(length(g), 1e-4);
        int dye = k % 6; vec3 hue = hue_(dye), own = hue_(dye + 2); float loud = heard(hash(k, 0));
        // Light comes up from the deep, and the music with it.
        float deep = z / 10.0; float glow = 1.0 + 0.85 * loud;
        float wide = 0.055;
        // What casts a shadow on it is the sheet above.
        float up = paper(k - 1, ray * z + (here - way(float(k - 1))) * smoothstep(0.0, 2.5, max(z - 1.0, 0.0)) * 0.28 + L * 0.34), shade = z > 1.0 ? smoothstep(-0.05, 0.42, up) : 0.0;
        if (m > -0.5 || z > 1.0) shade = max(shade, z > 1.0 ? smoothstep(-0.02, 0.16, mark(k - 1, ray * z + (here - way(float(k - 1))) * smoothstep(0.0, 2.5, max(z - 1.0, 0.0)) * 0.28 + L * 0.30)) : 0.0);
        // Its face: the paper, brighter to its cut edges on the side of the light, with a thin line of another color along them.
        float grainy = 0.97 + 0.05 * sin(p.x * 31.0 + a * 9.0) * sin(p.y * 27.0 - a * 7.0), bevel = smoothstep(0.075, 0.0, f) * dot(-out_, L), line = smoothstep(0.020 + px, 0.020, abs(f - 0.115));
        vec3 face = hue * (0.80 + 0.12 * a) * grainy * glow; face = mix(face, own * glow, line * 0.85); face *= 1.0 - mix(0.62, 0.34, light) * shade; face += mix(hue, vec3(1.0), 0.45) * max(bevel, 0.0) * 0.55 * (1.0 - light * 0.4); face *= 1.0 + min(bevel, 0.0) * 0.35;
        float w = exp(-pow((z - wave * 5.0) * 1.1, 2.0)) * exp(-wave * 0.5); face = mix(face, mix(own, vec3(1.0), 0.45) * 1.35, w * 0.8);
        float in_ = clamp(f / px + 0.5, 0.0, 1.0) * near;
        // The mark is of the other color, and lit.
        if (m > -0.5) { float on = clamp(m / px + 0.5, 0.0, 1.0) * near; vec3 lit = mix(mix(own, vec3(1.0), 0.30) * (1.0 + 0.6 * loud + 0.3 * kick), mix(ink.rgb, own, 0.30), light); lit *= 1.0 - 0.35 * shade; lit += smoothstep(0.03, 0.0, m) * 0.12; c += left * lit * on; left *= 1.0 - on; }
        // A veil of air on what is far.
        float air = 1.0 - exp(-deep * deep * 1.5); vec3 haze = mix(hue_((k0 + 9) % 6), mix(vec3(1.0), sky.rgb, light), 0.35) * (0.95 + 0.5 * bass); face = mix(face, haze, air);
        c += left * face * in_; left *= 1.0 - in_;
        // Its thickness: what is seen of the sides of the cut.
        // The nearer it is the finer the steps, so that no corner looks like a saw.
        float wall = 0.0; int steps = int(mix(80.0, 7.0, smoothstep(0.3, 3.5, z)));
        // Far from any edge there is nothing to look for, so it goes there at once.
        float least = 1.0 / float(steps), run = max(length(ray) * wide * (2.4 + z), 1e-4), part = 0.0, off = min(-f * steep, -m);
        for (int j = 1; j <= steps && left > 0.01 && part < 0.999; ++j) {
            part += max(least, off * 0.35 / run); if (part > 1.0 + least) break; part = min(part, 1.0);
            vec2 q = p + ray * wide * part * (2.4 + z); float there = paper(k, q), sign_ = m > -0.9 ? mark(k, q) : -1.0, s = clamp(there / steep / px + 0.5, 0.0, 1.0), t = clamp(sign_ / px + 0.5, 0.0, 1.0), sum = max(s, t) * near; off = min(-there, -sign_);
            if (sum > wall) { float day = 0.42 + 0.30 * max(dot(out_, L), 0.0) - 0.15 * part, x = (sum - wall) / max(1.0 - wall, 0.01); vec3 one = mix(s >= t ? hue : own, vec3(1.0), 0.05) * day * glow; one = mix(one, mix(one, hue, 0.4), light); c += left * mix(one, haze, air) * x; left *= 1.0 - x; wall = sum; }
        }
        if (left < 0.01) break;
    }
    if (side_ > 0.5 || moving < 0.5) { vec3 end = mix(hue_((k0 + 9) % 6), mix(vec3(1.0), sky.rgb, light), 0.55) * (1.05 + 0.6 * bass); FRAGCOLOR = vec4(c + left * end, 1.0); }
    else { if (left > 0.99) discard; FRAGCOLOR = vec4(c / (1.0 - left), 1.0 - left); }
}
