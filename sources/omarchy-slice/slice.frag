VARYING vec2 spot;
VARYING vec3 heartZ;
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
// The theme's colors in a circle, as deep as they go.
vec3 deep_(vec3 c) { float low = min(c.r, min(c.g, c.b)), high = max(c.r, max(c.g, c.b)); return mix(max(c - low * 0.80, 0.0) * high / max(high - low * 0.80, 0.05), c * 0.96, light * 0.35); }
vec3 dye(int n) { n %= 6; return n < 3 ? (n == 0 ? dye0 : n == 1 ? dye1 : dye2) : n == 3 ? dye3 : n == 4 ? dye4 : dye5; }
vec3 raw(int n) { n %= 6; return n < 3 ? (n == 0 ? hueR.rgb : n == 1 ? hueY.rgb : hueG.rgb) : n == 3 ? hueC.rgb : n == 4 ? hueB.rgb : hueM.rgb; }
vec3 hue_(float n)
{
    n = mod(n, 6.0); int i = int(n); n -= float(i); if (n < 0.001) return dye(i);
    i += int(first + 0.5); return deep_(mix(raw(i), raw(i + 1), smoothstep(0.3, 0.7, n)));
}
float cover(float d, float px) { return clamp(d / px + 0.5, 0.0, 1.0); }
vec2 sign_(vec2 at, float size, float px)
{
    vec2 uv = vec2(at.x, at.y) / (size * 3.3333333) + 0.5;
    // Its picture has a border, further than its glow goes.
    if (max(abs(uv.x - 0.5), abs(uv.y - 0.5)) > 0.35) return vec2(0.0);
    vec4 m = texture(mask, uv); float soft = clamp(px / size, 0.12, 0.5);
    return vec2(smoothstep(0.5 - soft, 0.5 + soft, m.r), m.g);
}

// Six creatures, each cut out of four dimensions. How far q, a place in them, is from the one
// of this theme; r2 is how far its place in our space is from the middle, squared.
float body(vec4 q, float r2)
{
    float d;
    if (creature < 0.5 || creature > 4.5) {         // A cube of four dimensions with holes in its holes.
        q *= 1.12; vec4 e = abs(q); d = max(max(e.x, e.y), max(e.z, e.w)) - 1.0; float s = 1.0;
        for (int i = 0; i < (creature > 4.5 ? 3 : 4); ++i) {
            // So far out no smaller hole is nearer.
            vec4 r = abs(1.0 - 3.0 * abs(mod(q * s, 2.0) - 1.0)); s *= 3.0; if (d * s >= 1.0) break;
            float a = max(min(r.x, r.y), min(r.z, r.w)), b = min(max(r.x, r.y), max(r.z, r.w));
            d = max(d, ((creature < 0.5 || i == 1 ? min(a, b) : max(a, b)) - 1.0) / s);
        }
        d /= 1.12;
    } else if (creature < 1.5) {                    // Corners made of corners.
        q /= 1.55;
        for (int i = 0; i < 4; ++i) {
            q = abs(q);
            if (q.x < q.y) q.xy = q.yx; if (q.x < q.z) q.xz = q.zx; if (q.x < q.w) q.xw = q.wx;
            q.x -= 0.5; q *= 2.0;
        }
        q = abs(q); d = (q.x + q.y + q.z + q.w - 1.0) * (0.5 / 16.0 * 1.55);
    } else if (creature < 2.5) {                    // A coral: one sheet that parts all of space in two.
        float k = 4.4; d = max((abs(dot(sin(q * k), cos(q.yzwx * k))) - 0.42) / (k * 1.75), sqrt(r2) - 1.42);
    } else if (creature < 3.5) {                    // Rings in rings, that are all linked.
        q /= 1.24; float r = length(vec2(length(q.xy) - 0.88, length(q.zw))), n = clamp(floor(r / 0.21 + 0.5), 1.0, 3.0), u = atan(q.y, q.x), v = atan(q.w, q.z);
        float x = (n == 2.0 ? u * 2.0 + v * 3.0 : u * 3.0 - v * 2.0) * 0.15915494 + time * 0.03 * (n - 2.0), y = 0.5 - abs(fract(x) - 0.5);
        d = max(abs(r - n * 0.21) - 0.030, (0.13 - y) * 0.55 * min(1.0, r * 2.5));
    } else {                                        // A flower of twenty four, of twenty four.
        q /= 1.12;
        for (int i = 0; i < 3; ++i) {
            q = abs(q);
            if (q.x < q.y) q.xy = q.yx; if (q.z < q.w) q.zw = q.wz; if (q.x < q.z) q.xz = q.zx; if (q.y < q.w) q.yw = q.wy; if (q.y < q.z) q.yz = q.zy;
            if (i < 2) q = q * 3.0 - vec4(2.0, 2.0, 0.0, 0.0);
        }
        d = max(q.x - 1.0, (q.x + q.y + q.z + q.w - 2.0) * 0.5) * (1.12 / 9.0);
    }
    // Room for its heart.
    return r2 < 0.3844 || d < 0.0 ? max(d, 0.62 - sqrt(r2)) : d;
}
float near_(vec3 p) { return body(turn * vec4(p, slide), dot(p, p)); }
// Which of its colors it has there, and how far down it is, 0 on its skin.
vec2 what_(vec3 p)
{
    vec4 q = turn * vec4(p, slide); vec2 what = vec2(0.0);
    if (creature < 0.5 || creature > 4.5) {
        q *= 1.12; vec4 e = abs(q); float d = max(max(e.x, e.y), max(e.z, e.w)) - 1.0, s = 1.0;
        for (int i = 0; i < (creature > 4.5 ? 3 : 4); ++i) {
            vec4 r = abs(1.0 - 3.0 * abs(mod(q * s, 2.0) - 1.0)); s *= 3.0;
            float a = max(min(r.x, r.y), min(r.z, r.w)), b = min(max(r.x, r.y), max(r.z, r.w)), c = ((creature < 0.5 || i == 1 ? min(a, b) : max(a, b)) - 1.0) / s;
            if (c > d) { d = c; what = vec2(float(i) + 1.0, float(i + 1) * 0.25); }
        }
    } else if (creature < 1.5) {
        q = abs(q / 1.55); what = vec2(q.x > max(q.y, max(q.z, q.w)) ? 0.0 : q.y > max(q.z, q.w) ? 1.0 : q.z > q.w ? 2.0 : 3.0, clamp(1.35 - length(q), 0.0, 1.0));
    } else if (creature < 2.5) {
        what = vec2(dot(sin(q * 4.4), cos(q.yzwx * 4.4)) > 0.0 ? 0.0 : 2.0, clamp(1.45 - length(p), 0.0, 1.0));
    } else if (creature < 3.5) {
        q /= 1.24; float r = length(vec2(length(q.xy) - 0.88, length(q.zw))), n = clamp(floor(r / 0.21 + 0.5), 1.0, 3.0), u = atan(q.y, q.x), v = atan(q.w, q.z);
        what = vec2(n + mod(floor((n == 2.0 ? u * 2.0 + v * 3.0 : u * 3.0 - v * 2.0) * 0.15915494 + time * 0.03 * (n - 2.0)), 2.0) * 3.0, 1.0 - n / 3.0);
    } else {
        q /= 1.12;
        for (int i = 0; i < 2; ++i) {
            q = abs(q);
            if (q.x < q.y) q.xy = q.yx; if (q.z < q.w) q.zw = q.wz; if (q.x < q.z) q.xz = q.zx; if (q.y < q.w) q.yw = q.wy; if (q.y < q.z) q.yz = q.zy;
            if (i < 1) q = q * 3.0 - vec4(2.0, 2.0, 0.0, 0.0);
        }
        what = vec2(floor(q.y * 2.3) + (q.z > 0.4 ? 3.0 : 0.0), clamp(1.0 - q.x * 0.7, 0.0, 1.0));
    }
    // Its room is as deep as it goes.
    float room = 0.62 - length(p); if (room > -0.002 && room >= near_(p)) what.y = 1.0;
    return what;
}
// None of it is outside this box of four dimensions, so a ray starts and ends there.
void within(vec4 q, vec4 go, inout float t0, inout float t1)
{
    if (creature > 1.5 && creature < 2.5) return;
    vec4 most = creature < 0.5 || creature > 4.5 ? vec4(0.925) : creature < 1.5 ? vec4(1.58) : creature < 3.5 ? vec4(9.0, 9.0, 0.86, 0.86) : vec4(1.155);
    vec4 by = 1.0 / (go + vec4(equal(go, vec4(0.0))) * 1e-9), a = (-most - q) * by, b = (most - q) * by, lo = min(a, b), hi = max(a, b);
    t0 = max(t0, max(max(lo.x, lo.y), max(lo.z, lo.w))); t1 = min(t1, min(min(hi.x, hi.y), min(hi.z, hi.w)));
}
// The mark, in its heart; p goes along it, up it and through it.
float heart(vec3 p)
{
    float v = (texture(outline, vec2(p.x, p.y) / (0.36 * 3.3333333) + 0.5).r - 0.5) * 8.0 * 0.36 / 7.5;
    float o = max(abs(p.x), abs(p.y)) - 0.40; if (o > 0.0) v = max(v, o);
    return max(v, abs(p.z) - 0.045);
}

// The place it is in, by the direction one looks: large, plain and of the theme's colors.
vec3 place_(vec3 d, float px)
{
    vec2 q = d.xy / (0.55 + abs(d.z)); float r = length(q) * 1.9, n, x, w;
    vec3 c;
    if (place < 0.5) {              // Rays.
        x = atan(q.y, q.x) * 2.5464791 + time * 0.05 + r * 0.55; n = floor(x); x -= n; w = px * 2.6 / max(r, 0.05);
        n = mod(n, 16.0); c = mix(hue_(mod(n, 2.0) * 1.0 + 3.0), hue_(mod(n + 15.0, 2.0) * 1.0 + 3.0), 1.0 - cover(x, w));
        c *= 0.62 + 0.75 * heard(mod(n, 16.0) / 15.0);
    } else if (place < 1.5) {       // Rings.
        x = r * 4.2 - time * 0.14 - kick * 0.15; n = floor(x); x -= n; w = px * 9.0;
        vec3 one = hue_(mod(n, 3.0) + 2.0), two = hue_(mod(n + 2.0, 3.0) + 2.0);
        c = mix(two, one, cover(x, w)); c *= (0.55 + 0.35 * x) + 0.75 * heard(clamp(r * 0.55, 0.0, 1.0));
    } else if (place < 2.5) {       // Steps of a stair, crosswise.
        x = (q.x * 0.8 + q.y) * 3.4 + 0.5 + 0.15 * sin(time * 0.1); n = floor(x); x -= n; w = px * 7.0;
        c = mix(hue_(mod(n + 5.0, 6.0) * 0.5 + 2.0), hue_(mod(n, 6.0) * 0.5 + 2.0), cover(x, w)); c *= (0.42 + 0.5 * x) + 0.8 * heard(fract(n * 0.37));
    } else {                        // Marks, all over.
        vec2 g = q * 4.0 + vec2(time * 0.03, 0.0); g.x += mod(floor(g.y), 2.0) * 0.5; vec2 k = floor(g); float l = heard(fract(k.x * 0.37 + k.y * 0.23));
        vec2 s = sign_(fract(g) - 0.5, 0.24 + 0.10 * l, px * 8.0);
        c = hue_(3.0) * (0.42 + 0.25 * d.y); c = mix(c, hue_(4.0 + mod(k.x + k.y, 2.0)) * (0.9 + 0.9 * l), s.x) + hue_(4.0) * s.y * l * 0.5;
    }
    c *= mix(0.62 + 0.38 * smoothstep(0.1, 1.2, r), 1.0, light);
    // On paper a color is thinner, and a gray one much more so.
    float high = max(c.r, max(c.g, c.b)), gray_ = 1.0 - smoothstep(0.02, 0.20, high - min(c.r, min(c.g, c.b)));
    return mix(c, mix(c / max(high, 0.4), sky.rgb, 0.30 + 0.40 * gray_), light);
}

void MAIN()
{
    // While a theme goes and another comes, the new one is inside a circle that grows.
    float rim = 1.0;
    if (moving > 0.5) { rim = length(spot) - front * reach * 1.1 + 0.03 * sin(atan(spot.y, spot.x) * 7.0 + time * 4.0) * front; if ((rim < 0.0) != (side_ > 0.5)) discard; }

    vec3 o = vec3(0.0, 0.0, dolly), d = normalize(vec3(spot + sway, -1.75)); float px = grain / 1.75;
    vec3 back = place_(d, px), c = back;
    // Its shadow, on what is behind.
    c *= 1.0 - 0.45 * alive * smoothstep(1.0, 0.25, length(spot + vec2(-0.12, 0.16)));

    // The ball that holds all of it, smaller the further from its middle the slice is.
    float most = creature < 0.5 || creature > 4.5 ? 3.25 : creature < 1.5 ? 2.48 : creature < 2.5 ? 2.12 : creature < 3.5 ? 3.66 : 2.58; if (creature < 1.5 || creature > 2.5) most = max(most - slide * slide, 0.42);
    float b = dot(o, d), o2 = dot(o, o), h = b * b - o2 + most; vec4 from = turn * vec4(o, slide), go = turn * vec4(d, 0.0);
    float t0 = 0.0, t1 = -1.0; bool face = false;
    if (h > 0.0 && alive > 0.0) {
        h = sqrt(h); t0 = max(-b - h, 0.0); t1 = -b + h;
        // What is on this side of the cut is gone.
        float side = dot(o, cut.xyz) - cut.w, along = dot(d, cut.xyz), at = -side / along;
        if (along < 0.0) { if (at > t0) { t0 = at; face = true; } } else t1 = min(t1, at);
        float was = t0; within(from, go, t0, t1); if (t0 > was + 1e-5) face = false;
    }
    float t = t0, best = 1e9, bestT = t0, u = 0.0; bool hit = false; int n = 0;
    if (t1 > t0) for (; n < 96; ++n) {
        u = body(from + go * t, o2 + (2.0 * b + t) * t); float e = px * t;
        if (u < e * 0.6) { hit = true; break; }
        if (u / e < best) { best = u / e; bestT = t; }
        t += u; if (t > t1) break;
    }
    // Rays that pass by closer than a pixel see some of it: soft edges.
    float seen = hit ? 1.0 : clamp(1.3 - best * 0.8, 0.0, 1.0); if (!hit) t = bestT;
    vec3 hot_ = mix(dye(1), vec3(1.0), 0.55), warm = mix(dye(1), vec3(1.0), 0.25); float beat = 0.75 + 1.3 * kick + 0.5 * bass;
    if (seen > 0.0 && t1 > t0) {
        vec3 p = o + d * t, L = normalize(vec3(-0.45, 0.75, 0.55)); bool open_ = face && n == 0 && hit;
        float e = max(px * t * 0.7, 0.0006); vec2 k = vec2(1.0, -1.0), what = what_(p);
        vec3 N = open_ ? cut.xyz : normalize(k.xyy * near_(p + k.xyy * e) + k.yyx * near_(p + k.yyx * e) + k.yxy * near_(p + k.yxy * e) + k.xxx * near_(p + k.xxx * e) + 1e-9);
        vec3 R = reflect(d, N); float up = max(dot(N, L), 0.0), glint = max(dot(R, L), 0.0), shade = open_ ? 1.0 : 0.0, ao = 1.0;
        // Porcelain and what glows have no use for a shadow where no light falls.
        if (!open_ && (up > 0.0 || glint > 0.0 || stuff > 2.5 || (stuff > 0.5 && stuff < 1.5))) {
            vec3 q = p + N * 0.006; vec4 a = turn * vec4(q, slide), l = turn * vec4(L, 0.0); float q2 = dot(q, q), ql = dot(q, L), gone = dot(q, cut.xyz) - cut.w, by = dot(L, cut.xyz), s = 0.02; shade = 1.0;
            for (int i = 0; i < 18 && gone + by * s <= 0.0; ++i) { float r2 = q2 + (2.0 * ql + s) * s, v = body(a + l * s, r2); shade = min(shade, 10.0 * v / s); s += clamp(v, 0.015, 0.20); if (shade < 0.02 || s > 1.6 || (r2 > most && ql + s > 0.0)) break; }
            shade = clamp(shade, 0.0, 1.0);
        }
        if (!open_) ao = 0.18 + 0.82 * (clamp(near_(p + N * 0.05) / 0.05, 0.0, 1.0) * 0.5 + clamp(near_(p + N * 0.18) / 0.18, 0.0, 1.0) * 0.5);
        float day = up * shade, edge_ = pow(1.0 - max(dot(N, -d), 0.0), 3.0), far2 = dot(p, p);
        vec3 glass = place_(normalize(vec3(R.xy, -abs(R.z) - 0.05)), px * 6.0);
        float shine = pow(glint, 40.0) * shade, loud = heard(fract(what.x * 0.29 + 0.1)), fill = 0.5 + 0.5 * N.y;
        vec3 one = hue_(what.x), base = one, paper;
        // What its heart lights.
        float fire = max(dot(N, -p) / sqrt(far2), 0.0) * 0.42 / (0.15 + far2) * beat * (0.35 + 0.65 * ao);
        if (open_) {
            // Cut open: layer upon layer.
            float x = -u * 16.0, m = floor(x); x -= m; base = hue_(what.x + m + 1.0); float l = heard(fract(m * 0.21));
            c = mix(base, hue_(what.x + m + 2.0), smoothstep(0.9, 1.0, x)) * (0.55 + 0.45 * x + 1.0 * l) * mix(0.7, 1.0, m > 0.5 ? 1.0 : x); paper = mix(base, sky.rgb, 0.45 * x);
            c += glass * 0.12 + shine * 0.3;
        } else if (stuff < 0.5) {       // Porcelain.
            c = base * (0.95 * day + 0.34 * fill * ao + loud) + glass * (0.06 + 0.8 * edge_) * ao + shine * 0.9;
            paper = mix(base * 0.42, mix(base, vec3(1.0), 0.20), clamp(0.15 + 0.85 * day, 0.0, 1.0)) * (0.45 + 0.55 * ao) + shine * 0.5;
        } else if (stuff < 1.5) {       // Metal.
            vec3 tint = mix(vec3(1.0), base * 1.25, 0.70); c = glass * tint * (0.15 + 1.0 * ao) * (0.55 + 0.6 * shade) + base * (0.45 * day + loud) + shine * 1.6;
            paper = mix(glass, base, 0.6) * (0.35 + 0.65 * ao) * (0.65 + 0.35 * shade) + shine;
        } else if (stuff < 2.5) {       // Something that glows, the more the further in.
            c = base * (0.55 * day + 0.25 * fill * ao) + mix(hue_(what.x + 1.0), vec3(1.0), 0.15) * what.y * what.y * (0.30 + 1.2 * loud) + hue_(what.x + 2.0) * edge_ * 0.8 * ao + shine * 0.6;
            paper = mix(base, hue_(what.x + 1.0), what.y) * (0.45 + 0.55 * ao) * (0.65 + 0.45 * day);
        } else {                        // Of one color on each side.
            vec3 a = abs(N); float w = a.y > max(a.x, a.z) ? (N.y > 0.0 ? 1.0 : 4.0) : a.x > a.z ? (N.x > 0.0 ? 3.0 : 2.0) : 0.0;
            base = hue_(what.x * 0.5 + w); c = base * (0.55 + 0.45 * shade) * (0.25 + 0.75 * ao) * (0.75 + 0.35 * fill) + base * loud * 0.9 + shine * 0.3; paper = base * (0.45 + 0.55 * ao) * (0.72 + 0.32 * shade);
        }
        if (!open_) { c += (base * 0.6 + 0.4) * warm * fire * 1.5; paper = mix(paper, hot_, clamp(fire * 0.45, 0.0, 0.8)); }
        c = mix(c, paper, light);
        // A pulse runs through it.
        if (wave < 12.0) { float w = (length(p) - wave * 1.4 + 0.1) * 7.0; c = mix(c, mix(dye(1), vec3(1.0), 0.5) * 1.5, exp(-w * w - wave * 1.2) * 0.85); }
        c = mix(back, c, seen);
    }
    // Its heart, and the light around it.
    if (alive > 0.0) {
        float size = smoothstep(0.0, 0.5, alive), stop = seen > 0.5 && t1 > t0 ? t : 1e9; h = b * b - o2 + 0.40;
        if (h > 0.0 && size > 0.02) {
            // Only in the thin box around it is there anything to look for.
            vec3 a = vec3(dot(o, heartX), dot(o, heartY), dot(o, heartZ)), go_ = vec3(dot(d, heartX), dot(d, heartY), dot(d, heartZ)), by = 1.0 / (go_ + vec3(equal(go_, vec3(0.0))) * 1e-9), box = vec3(0.43, 0.43, 0.075) * size, lo = min((-box - a) * by, (box - a) * by), hi = max((-box - a) * by, (box - a) * by);
            float s = max(max(lo.x, max(lo.y, lo.z)), 0.0), end = min(min(hi.x, min(hi.y, hi.z)), stop), near = 1e9, v = 1.0; bool in_ = false;
            for (int i = 0; i < 40 && s < end; ++i) { v = heart((a + go_ * s) / size) * size; near = min(near, v / (px * s)); if (v < px * s * 0.5) { in_ = true; break; } s += v * 0.9; }
            if (near < 1.2 && s < stop + 0.02) {
                float side = abs(a.z + go_.z * s) / size / 0.045;
                vec3 w = side < 0.92 ? mix(dye(1) * (0.35 + 0.35 * beat), mix(ink.rgb, dye(1), 0.45), light) : mix(mix(dye(1), vec3(1.0), 0.78) * (0.95 + 0.35 * beat), ink.rgb, light);
                c = mix(c, w, in_ ? 1.0 : clamp(1.2 - near, 0.0, 1.0));
            }
            // The air in there.
            vec3 q = o + d * min(-b, stop); float air = exp(-dot(q, q) * 9.0); c += warm * air * 0.16 * beat * size * (1.0 - light);
        }
    }
    if (moving > 0.5) { float hot = exp(-abs(rim) * 26.0); c = mix(c, mix(dye(1), vec3(1.0), 0.55) * mix(1.6, 1.0, light), hot); }
    FRAGCOLOR = vec4(c, 1.0);
}
