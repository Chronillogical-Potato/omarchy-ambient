VARYING vec2 spot;
// The theme's six colors, worked out once for the whole picture in plane.vert.
VARYING vec3 dye0;
VARYING vec3 dye1;
VARYING vec3 dye2;
VARYING vec3 dye3;
VARYING vec3 dye4;
VARYING vec3 dye5;

// How loud the music is at t, from its lowest band (0) to its highest (1).
float heard(float t)
{
    if (quiet > 0.5) return 0.0;
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i >> 2][i & 3], spectrum[j >> 2][j & 3], b - float(i));
}
vec3 hue_(int n) { n %= 6; return n < 3 ? (n == 0 ? dye0 : n == 1 ? dye1 : dye2) : n == 3 ? dye3 : n == 4 ? dye4 : dye5; }
float cover(float d, float px) { return clamp(d / px + 0.5, 0.0, 1.0); }
// How much of a point is in the mark, its glow, and the light far around it.
vec3 sign_(vec2 at, float size, float px)
{
    vec2 uv = vec2(at.x, at.y) / (size * 3.3333333) + 0.5;
    if (max(abs(uv.x - 0.5), abs(uv.y - 0.5)) > 0.49) return vec3(0.0);
    vec4 m = texture(mask, uv); float soft = clamp(px / size * 1.5, 0.08, 0.5);
    return vec3(smoothstep(0.5 - soft, 0.5 + soft, m.r), m.g, m.b);
}
// Every world has a number, and so have those behind its doors. scene.qml counts the same way.
uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
uint behind(uint id, int face) { return scramble(id * 6u + uint(face) + 0x3c6ef372u) >> 8; }
bool door(uint id, int face) { return face == 0 || (face < 5 && (scramble(id * 6u + uint(face) + 0x1b873593u) & 3u) != 0u); }
// What a world is made of, and which of the colors it has. Each theme has three of the six stuffs.
int stuff_(uint id) { return (int(stuff + 0.5) + int((id >> 3) % 3u) * 2 + int((id >> 9) % 5u) / 4) % 6; }
int dye(uint id) { return int((id >> 5) % 6u); }

const float DOOR = 0.62;

// The six sides of a world: ahead, right, left, up, down, and the one we came by. Axes of a
// side, as they are the x, y and z of the world behind its door.
void axes(int face, out vec3 u, out vec3 v, out vec3 n)
{
    vec3 X = vec3(1.0, 0.0, 0.0), Y = vec3(0.0, 1.0, 0.0), Z = vec3(0.0, 0.0, 1.0);
    if (face == 0) { u = X; v = Y; n = Z; } else if (face == 1) { u = -Z; v = Y; n = X; } else if (face == 2) { u = Z; v = Y; n = -X; }
    else if (face == 3) { u = X; v = -Z; n = Y; } else if (face == 4) { u = X; v = Z; n = -Y; } else { u = -X; v = Y; n = -Z; }
}
// A world with no walls: what is out there in the direction d.
vec3 open_(uint id, vec3 d, float px)
{
    int k = dye(id); float y = d.y + 0.08 * sin(d.x * 5.0 + time * 0.2);
    vec3 a = hue_(k), b = hue_(k + 1), c = mix(a, b, smoothstep(-0.55, 0.75, y)); c *= 0.55 + 0.45 * smoothstep(-0.7, 0.5, y);
    float n = floor(y * 7.0 + 20.0), x = fract(y * 7.0 + 20.0); c *= 0.86 + 0.24 * x + 0.5 * heard(fract(n * 0.17));
    const vec3 s = vec3(0.3490290, 0.2792232, 0.8975032); float r = acos(clamp(dot(d, s), -1.0, 1.0)); vec3 sun = mix(hue_(k + 3), vec3(1.0), 0.35);
    c = mix(c, sun * (0.95 + 0.6 * kick), cover(0.26 + 0.03 * bass - r, px * 2.0)); c += sun * 0.40 * exp(-max(r - 0.26, 0.0) * 6.0);
    return c;
}
// The wall of a world at q, -1..1, as it is on that side.
vec3 wall(uint id, int kind, int face, vec2 q, float px)
{
    int k = dye(id); vec3 a = hue_(k), b = hue_(k + 1), e = hue_(k + 3), c; float r = max(abs(q.x), abs(q.y));
    float day = face == 3 ? 1.12 : face == 4 ? 0.62 : face == 1 ? 0.92 : face == 2 ? 0.74 : 0.84;
    if (kind == 0) {            // Marks, that light up.
        vec2 g = (q * 0.5 + 0.5) * 7.0, m = floor(g); float l = heard(fract(m.x * 0.143 + m.y * 0.37 + float(face) * 0.2));
        vec3 s = sign_(fract(g) - 0.5, 0.30, px * 3.5); c = a * day * 0.72; c = mix(c, mix(b, vec3(1.0), 0.12) * (0.75 * day + 1.0 * l), s.x) + b * s.y * l * 0.6;
    } else if (kind == 2) {     // The music itself, in columns.
        float x = (q.x * 0.5 + 0.5) * 16.0, m = floor(x), f = abs(fract(x) - 0.5), h = 0.10 + 0.85 * spectrum[int(m) / 4][int(m) % 4], y = q.y * 0.5 + 0.5, cell = abs(fract(y * 24.0) - 0.5);
        float on = cover(0.38 - f, px * 8.0) * cover(0.36 - cell, px * 12.0), lit = cover(h - floor(y * 24.0) / 24.0, 0.01);
        c = a * 0.20 * day + mix(b, e, y) * on * (0.16 + 1.05 * lit);
    } else if (kind == 3) {     // Steps around the door.
        float x = (r - DOOR) * 13.0 - time * 0.4, m = floor(x), f = x - m; bool wide = abs(q.x) > abs(q.y); float side = wide ? (q.x > 0.0 ? 0.80 : 1.05) : (q.y > 0.0 ? 0.66 : 1.18);
        vec3 one = mod(m, 2.0) < 0.5 ? a : b, two = mod(m, 2.0) < 0.5 ? b : a; c = mix(two, one, cover(f, px * 13.0)) * (0.55 + 0.45 * f) * side * mix(day, 1.0, 0.4) * (1.0 + 0.9 * heard(clamp((r - DOOR) * 2.6, 0.0, 1.0)));
    } else if (kind == 4) {     // Tiles that turn over.
        vec2 g = (q * 0.5 + 0.5) * 8.0, m = floor(g), f = fract(g) - 0.5; float w = cos(time * 0.8 + (m.x + m.y) * 0.55 + float(face)), half_ = 0.47 * max(abs(w), 0.04);
        float in_ = cover(half_ - abs(f.x), px * 4.0) * cover(0.47 - abs(f.y), px * 4.0); bool odd = mod(m.x + m.y, 2.0) > 0.5; vec3 t = (w > 0.0) == odd ? a : e;
        c = mix(b * 0.16, t * (0.45 + 0.60 * abs(w)) * day * (1.0 + 1.0 * heard(fract(m.x * 0.13 + m.y * 0.29))), in_);
    } else {                    // Ribbons.
        float x = (q.x + q.y + 0.25 * sin(q.x * 3.0 + time * 0.5)) * 3.0 + time * 0.25, m = floor(x), f = x - m;
        vec3 one = mod(m, 3.0) < 0.5 ? a : mod(m, 3.0) < 1.5 ? b : e, two = mod(m, 3.0) < 0.5 ? e : mod(m, 3.0) < 1.5 ? a : b; float swell = 0.62 + 0.55 * sin(f * 3.1415927);
        c = mix(two, one, cover(f, px * 4.5)) * swell * day * (1.0 + 0.8 * heard(fract(m * 0.21)));
    }
    // Darker into the corners.
    float corner = 1.0 - r; return c * (0.62 + 0.38 * smoothstep(0.0, 0.45, corner));
}

// The color of what is seen along d from o, and how far off it is.
vec4 look(vec3 o, vec3 d, uint id)
{
    float far = 0.0, left = 1.0; vec3 c = vec3(0.0); int face = 0;
    for (int i = 0; i < 16; ++i) {
        // Of the worlds that come, nothing further off is seen yet.
        if (leaving >= 0.0 && far > front + 1.8) break;
        int kind = stuff_(id); vec3 to = (sign(d) - o) / d; float t = min(to.x, min(to.y, to.z));
        // Some have water for a floor.
        if ((kind == 1 || kind == 2) && d.y < 0.0) {
            float w = (-0.80 - o.y) / d.y;
            if (w > 0.0 && w < t) {
                o += d * w; far += w; vec2 r = o.xz * 9.0; vec3 k = hue_(dye(id) + 1); d.y = -d.y;
                d = normalize(d + vec3(sin(r.x * 1.7 + r.y + time * 1.4), 0.0, sin(r.y * 2.1 - r.x * 0.8 + time * 1.1)) * 0.022 * (1.0 + 2.0 * bass)); d.y = abs(d.y) + 1e-4;
                c += left * k * 0.16; left *= 0.66; continue;
            }
        }
        far += t; vec3 p = o + d * t, u, v, n;
        face = t == to.z ? (d.z > 0.0 ? 0 : 5) : t == to.x ? (d.x > 0.0 ? 1 : 2) : (d.y > 0.0 ? 3 : 4);
        axes(face, u, v, n); vec2 q = vec2(dot(p, u), dot(p, v)); float r = max(abs(q.x), abs(q.y)), px = grain / 1.5 * far / max(dot(d, n), 0.12);
        bool way = door(id, face); uint next = 0u; vec3 beyond = vec3(0.0); float loud = 0.0;
        if (way) { next = behind(id, face); beyond = hue_(dye(next)); loud = heard(fract(float(next % 97u) * 0.061)); }
        // Each world has some air.
        float air = 1.0 - exp(-t * 0.060); c += left * air * hue_(dye(id)) * (0.55 + 0.3 * bass); left *= 1.0 - air;
        if (way && r < DOOR) {
            vec3 s = sign_(q, DOOR * 0.93, px);
            // The door is the mark. It is as bright as the world behind it is loud.
            vec3 own = hue_(dye(next) + 2), gate = mix(own, vec3(1.0), 0.18 + 0.16 * loud) * (0.88 + 0.5 * loud + 0.25 * kick); gate = mix(gate, mix(ink.rgb, own, 0.25), light);
            c += left * gate * s.x; left *= 1.0 - s.x; c += left * s.y * beyond * 0.22 * (0.5 + loud);
            if (left < 0.02) break;
            // It is as thick as its bars are wide: what is seen of their sides.
            d = vec3(dot(d, u), dot(d, v), dot(d, n)); float deep = 0.0; vec2 lean = d.xy / max(d.z, 0.05);
            // Where not even its light reaches, only one who looks very much askew sees them.
            if (s.z > 0.0 || max(abs(lean.x), abs(lean.y)) > 3.2) for (int j = 1; j <= 5; ++j) { float m = sign_(q + lean * 0.016 * float(j), DOOR * 0.93, px).x; if (m > deep) { float x = (m - deep) / max(1.0 - deep, 0.01); c += left * own * x * (0.50 - 0.05 * float(j)) * (1.0 + loud); left *= 1.0 - x; deep = m; } }
            if (left < 0.02) break;
            o = vec3(q, -1.0); id = next; continue;
        }
        vec3 w = kind == 1 ? open_(id, d, grain) : wall(id, kind, face, q, px);
        if (way) {
            // Its frame, and the light that falls out of it.
            float f = (r - DOOR) / 0.075; w += beyond * exp(-max(r - DOOR, 0.0) * 7.0) * (kind == 1 ? 0.0 : 0.55 + 0.9 * loud);
            bool wide = abs(q.x) > abs(q.y); float side = wide ? (q.x > 0.0 ? 0.55 : 1.0) : (q.y > 0.0 ? 0.80 : 1.25); vec3 bar = mix(beyond, vec3(1.0), 0.18) * side * (f < 0.5 ? 1.0 : 0.62) * (0.85 + 0.8 * loud);
            w = mix(w, bar, cover(1.0 - f, px / 0.075));
        }
        vec3 paper = w / max(max(w.r, max(w.g, w.b)), 0.55); float gray_ = 1.0 - smoothstep(0.02, 0.20, max(w.r, max(w.g, w.b)) - min(w.r, min(w.g, w.b))); w = mix(w, mix(paper, sky.rgb, 0.16 + 0.42 * gray_), light);
        c += left * w; left = 0.0; break;
    }
    // Far enough, there is only light.
    c += left * mix(hue_(dye(id)), vec3(1.0), 0.45) * 1.05;
    return vec4(c, far);
}

// What one ray sees, and whether it is of these worlds.
vec4 ray(vec2 s)
{
    vec3 d = normalize(sideways * s.x + up * s.y + ahead * 1.15 * (1.0 - 0.10 * rush * dot(s, s)));
    d += vec3(d.x == 0.0, d.y == 0.0, d.z == 0.0) * 1e-5;
    vec4 one = look(eye, d, uint(world + 0.5)); float seen = 1.0;
    // The worlds of the new theme come from the far end. What is nearer is still the old one.
    if (leaving >= 0.0) { float x = front - one.w; seen = smoothstep(-0.05, 0.05, x); one.rgb += mix(hue_(1), vec3(1.0), 0.6) * exp(-abs(x) * 3.5) * 1.3 * (1.0 - 0.6 * light); }
    if (wave < 16.0) { float w = (one.w - wave * 7.0) * 0.9; one.rgb += mix(hue_(2), vec3(1.0), 0.5) * exp(-w * w - wave * 0.6) * 0.7; }
    return vec4(one.rgb * seen, seen);
}

void MAIN()
{
    // A second ray only where the first differs from its neighbors': at the edges.
    vec4 sum = ray(spot + 0.25 * grain), by = fwidth(sum);
    if (by.r + by.g + by.b > 0.035 || by.a > 0.01) sum += ray(spot - 0.25 * grain); else sum *= 2.0;
    if (sum.a < 0.01) discard;
    FRAGCOLOR = vec4(sum.rgb / sum.a, sum.a * 0.5);
}
