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
vec3 hue_(float n)
{
    n = mod(n, 6.0);
    int i = int(n);
    vec3 all[7] = vec3[7](hueR.rgb, hueY.rgb, hueG.rgb, hueC.rgb, hueB.rgb, hueM.rgb, hueR.rgb);
    return deep_(mix(all[i], all[i + 1], smoothstep(0.25, 0.75, n - float(i))));
}
vec2 mul(vec2 a, vec2 b) { return vec2(a.x * b.x - a.y * b.y, a.x * b.y + a.y * b.x); }
vec2 conj_(vec2 a) { return vec2(a.x, -a.y); }
vec2 div_(vec2 a, vec2 b) { return mul(a, conj_(b)) / max(dot(b, b), 1e-20); }
vec2 turned(float a) { return vec2(cos(a), sin(a)); }

// A motion of the hyperbolic plane: z -> (a z + b) / (b* z + a*), in xy and zw.
vec4 after(vec4 f, vec4 g) { return vec4(mul(f.xy, g.xy) + mul(f.zw, conj_(g.zw)), mul(f.xy, g.zw) + mul(f.zw, conj_(g.xy))); }

struct Tile {
    vec2 at;        // where in its tile, from the middle, in the disc
    vec2 way;       // which way the picture's x runs there
    float edge;     // how far inside its nearest side, in hyperbolic lengths
    float corner;   // the same, for the second nearest
    float side;     // the angle its nearest side faces
    float pixel;    // how large a pixel is there
    vec2 name;      // a number of its own, that is smooth so it can not flicker
    float far;      // from where the tiling begins
};

// The picture onto the disc that holds the whole hyperbolic plane: how depends on the
// theme. What lies beyond the edge of one plane is another one, turned around.
vec2 disc(vec2 p, out vec2 d)
{
    if (model < 0.5) {          // The disc itself, and the outside.
        p *= 0.98;
        if (dot(p, p) > 1.0) { d = -div_(vec2(0.98, 0.0), mul(p, p)); return div_(vec2(1.0, 0.0), p); }
        d = vec2(0.98, 0.0); return p;
    }
    vec2 w = p, e = vec2(1.0, 0.0);
    if (model > 2.5) {          // A fan of them around a middle that is infinitely far.
        p -= vec2(0.25 * sin(time * 0.05), 0.15 * sin(time * 0.07));
        float r = max(length(p), 1e-4); w = vec2(log(r), atan(p.y, p.x)) * fan; e = div_(vec2(fan, 0.0), p); w.y += 0.785398 * 0.5;
    } else if (model > 1.5) {   // Half planes, with a horizon.
        w = mul(p - vec2(0.0, -0.22), turned(0.10 * sin(time * 0.043))) * 1.1; e = turned(0.10 * sin(time * 0.043)) * 1.1;
        if (w.y < 0.0) { w = -w; e = -e; }
        vec2 u = w + vec2(0.0, 1.0); d = mul(e, div_(vec2(0.0, 2.0), mul(u, u)));
        return div_(w - vec2(0.0, 1.0), u);
    } else { vec2 o = turned(0.35 + 0.15 * sin(time * 0.037)) * 0.62; w = mul(p, o); e = o; }
    // Bands, side by side.
    float k = floor(w.y / 1.5707963 + 0.5); w.y -= k * 1.5707963;
    if (mod(k, 2.0) > 0.5) { w = -w; e = -e; }
    float x = clamp(w.x, -12.0, 12.0) * 2.0, y = w.y * 2.0, q = cosh(x) + cos(y);
    vec2 z = vec2(sinh(x), sin(y)) / q;
    d = mul(e, vec2(1.0, 0.0) - mul(z, z));
    return z;
}

Tile find(vec2 z, vec2 d, vec4 view)
{
    float step_ = 6.2831853 / sides, t = tanh(inner), half_ = tanh(inner * 0.5);
    vec2 den = mul(conj_(view.zw), z) + conj_(view.xy), at = div_(mul(view.xy, z) + view.zw, den);
    vec4 back = vec4(vec2(1.0, 0.0), 0.0, 0.0); vec2 start = at;
    float ch = cosh(inner), sh = sinh(inner), k = 0.0;
    for (int i = 0; i < 18; ++i) {
        k = floor(atan(at.y, at.x) / step_ + 0.5);
        vec2 r = turned(-k * step_), p = mul(at, r);
        vec2 q = div_(p - vec2(half_, 0.0), vec2(1.0, 0.0) - half_ * p);
        if (q.x <= 0.0) break;
        // Over that side into the next tile, and half a turn, so the side it came through is
        // its first one: with an odd number of sides there is none across from it.
        back = after(vec4(0.0, 1.0, 0.0, 0.0), after(vec4(ch, 0.0, -sh, 0.0), after(vec4(turned(-k * step_ * 0.5), 0.0, 0.0), back)));
        at = -div_(p - vec2(t, 0.0), vec2(1.0, 0.0) - t * p);
    }
    Tile o;
    vec2 den2 = mul(conj_(back.zw), start) + conj_(back.xy), way = mul(d, div_(vec2(1.0, 0.0), mul(mul(den, den), mul(den2, den2))));
    // Its middle does not depend on the way there, nor does how it is turned, but for whole sides.
    vec2 mid = -div_(back.zw, back.xy); float lean = 2.0 * atan(back.y, back.x), fixed_ = mod(lean + 0.1, step_) - 0.1;
    vec2 fix = turned(fixed_ - lean);
    o.at = mul(at, fix); o.way = mul(way, fix);
    float s = atan(o.at.y, o.at.x), n = floor(s / step_ + 0.5); o.side = n * step_;
    float e[2]; float other = s - o.side > 0.0 ? o.side + step_ : o.side - step_;
    for (int i = 0; i < 2; ++i) { vec2 p = mul(o.at, turned(-(i == 0 ? o.side : other))), q = div_(p - vec2(half_, 0.0), vec2(1.0, 0.0) - half_ * p); e[i] = -asinh(2.0 * q.x / max(1.0 - dot(q, q), 1e-6)); }
    o.edge = e[0]; o.corner = e[1];
    float m = max(1.0 - dot(mid, mid), 1e-5); vec2 X = 2.0 * mid / m;
    o.name = vec2(0.5 + 0.5 * sin(X.x * 1.71 + X.y * 2.63 + 1.0), 0.5 + 0.5 * sin(X.x * 3.37 - X.y * 1.93 + 2.0));
    o.far = acosh(1.0 + 2.0 * dot(mid, mid) / m);
    o.pixel = length(o.way) * 2.0 / max(1.0 - dot(o.at, o.at), 1e-4) * grain;
    return o;
}
float cover(float d, float px) { return clamp(d / px + 0.5, 0.0, 1.0); }
// The mark in the middle of a tile; how much of the point is in it, and its glow.
vec2 sign_(vec2 at, float size, float px)
{
    vec2 uv = vec2(at.x, -at.y) / (size * 3.3333333) + 0.5;
    if (max(abs(uv.x - 0.5), abs(uv.y - 0.5)) > 0.5) return vec2(0.0);
    vec4 m = texture(mask, uv); float soft = clamp(px * 3.0, 0.12, 0.5);
    return vec2(smoothstep(0.5 - soft, 0.5 + soft, m.r), m.g);
}
// Which of the theme's six colors a tile has.
float dye(Tile t) { return floor(t.name.x * 5.999) + first; }

vec3 far_(vec2 z, vec2 d)
{
    // What is seen through the open tiles: the same plane, deeper down.
    Tile t = find(z, d * 1.0, below);
    float px = t.pixel, frame = cover(0.05 - t.edge, px), loud = heard(t.name.y);
    vec3 hue = hue_(dye(t) + 2.0), c = hue * (0.20 + 0.55 * smoothstep(0.0, 0.6, t.edge) + 0.8 * loud);
    vec3 paper = mix(hue, sky.rgb, 0.45 - 0.3 * loud);
    c = mix(c, paper, light);
    vec2 s = sign_(t.at, tanh(inner * 0.5) * 0.55, px);
    c = mix(c, mix(mix(hue_(dye(t) + 4.0), vec3(1.0), 0.3) * 1.3, ink.rgb, light), s.x * (1.0 - smoothstep(0.2, 0.6, px)));
    return mix(c, mix(sky.rgb * 0.3, ink.rgb, light * 0.5), frame * 0.8);
}

void MAIN()
{
    vec2 d, z = disc(spot, d);
    Tile t = find(z, d, view);
    float px = max(t.pixel, 1e-4), loud = heard(t.name.y), blur = smoothstep(0.35, 1.1, px), step_ = 6.2831853 / sides;
    // Going away, every tile shrinks to nothing, those in the middle first, and what comes is behind.
    float whole = 1.0, shrink = 0.0;
    if (leaving >= 0.0) {
        float when = length(spot) / reach * 0.62 + t.name.y * 0.10;
        shrink = clamp((leaving - when) / 0.28, 0.0, 1.0); shrink = shrink * shrink * (3.0 - 2.0 * shrink);
        whole = cover(t.edge - shrink * (inner + 0.05), px);
        if (shrink >= 1.0 || (whole <= 0.0)) discard;
    }
    vec2 unit = t.way / max(length(t.way), 1e-12);
    // From the tile to the picture: a direction there, as it is seen here.
    vec2 out_ = mul(turned(t.side), conj_(unit));
    vec3 L = normalize(vec3(-0.45 + 0.3 * lean.x, 0.65 + 0.3 * lean.y, 0.62));
    float hueN = dye(t); vec3 hue = hue_(hueN), other = hue_(hueN + 1.0 + floor(t.name.y * 3.0)), third = hue_(hueN + 3.0);
    vec3 metal = mix(mix(third, vec3(1.0), 0.15), ink.rgb, 0.25);
    float size = tanh(inner * 0.5), rim = 0.075 + 0.02 * kick, bare = 0.0;
    vec3 c, paper; float glow = 0.0;

    // The frames: rounded bars of metal along every side.
    float bar = clamp(t.edge / rim, 0.0, 1.0); vec3 nb = normalize(vec3(out_ * (bar - 0.35) * -1.4, 0.8));
    float lit = max(dot(nb, L), 0.0), shine = pow(max(dot(reflect(-L, nb), vec3(0.0, 0.0, 1.0)), 0.0), 18.0), frame = cover(rim - t.edge, px);

    bool open_ = t.name.y > 0.60 && style < 1.5;
    if (style < 0.5) {              // Glass in leads, some of it open.
        float deep = smoothstep(rim, inner * 0.9, t.edge);
        float ripple = sin(t.at.x * 23.0 + t.name.x * 40.0) * sin(t.at.y * 19.0 + t.name.y * 30.0) * 0.5 + 0.5;
        c = hue * (0.42 + 0.50 * deep + 0.14 * ripple + 1.1 * loud); paper = mix(hue, sky.rgb, 0.12 + 0.35 * deep - 0.3 * loud);
        // Light falls in from one side.
        c += mix(hue, vec3(1.0), 0.35) * 0.35 * smoothstep(0.10, 0.0, abs(t.edge - rim - 0.03)) * max(dot(out_, -L.xy), 0.0);
    } else if (style < 1.5) {       // Shafts, with steps on the way down.
        vec2 look = mul(vec2(spot * -0.20 + lean * 0.16), unit);
        float hit = 1.0, depth = 0.0, wall = 0.0, face = t.side; vec2 at = t.at;
        for (int i = 1; i <= 14; ++i) {
            depth = float(i) / 14.0; vec2 p = t.at + look * depth * size * 1.1;
            float s = atan(p.y, p.x), n = floor(s / step_ + 0.5) * step_, along = dot(p, turned(n));
            // Three ledges, each further in.
            float ledge = 0.84 - 0.13 * floor(min(depth, 0.99) * 3.0);
            at = p; face = n;
            if (along > size * ledge) { wall = 1.0; break; }
        }
        vec2 f = mul(turned(face), conj_(unit)); float day = wall > 0.5 ? 0.35 + 0.65 * max(dot(-f, L.xy), 0.0) : 0.95, ring = floor(min(depth, 0.99) * 3.0);
        vec3 k = mix(hue, other, mod(ring, 2.0));
        c = k * day * mix(1.15, 0.45, depth * wall) * (0.9 + 0.8 * loud); paper = mix(k, sky.rgb, 0.10 + 0.25 * day) * mix(1.0, 0.72, depth * wall);
        // The mark lies on the floor, and lights the shaft.
        if (wall < 0.5) { c = mix(sky.rgb * 0.35, k, 0.30 + 0.5 * loud); paper = mix(k, sky.rgb, 0.62); t.at = at; } else bare = 1.0;
        c += third * 0.30 * wall * smoothstep(0.35, 1.0, depth) * (0.6 + loud);
    } else if (style < 2.5) {       // Cut stones.
        float table = cover(t.edge - inner * 0.52, px), crown = cover(t.edge - inner * 0.26, px);
        vec2 half2 = mul(turned(t.side + (dot(mul(t.at, turned(-t.side)), vec2(0.0, 1.0)) > 0.0 ? 0.25 : -0.25) * step_), conj_(unit));
        vec3 n1 = normalize(vec3(out_ * 0.95, 0.75)), n2 = normalize(vec3(half2 * 0.55, 0.85)), n = normalize(mix(mix(n1, n2, crown), vec3(0.0, 0.0, 1.0), table));
        float day = max(dot(n, L), 0.0), spark = pow(max(dot(reflect(-L, n), vec3(0.0, 0.0, 1.0)), 0.0), 12.0), flip = 0.5 + 0.5 * sin(dot(n.xy, vec2(7.0, 5.0)) * 3.0 + time * 0.6 + t.name.x * 9.0);
        c = mix(hue, other, flip * 0.6) * (0.16 + 1.05 * day + 0.25 * table + 0.9 * loud * (0.4 + table)) + vec3(1.0) * spark * 0.35;
        paper = mix(mix(hue, other, flip * 0.6), sky.rgb, 0.55 * day) ;
    } else {                        // Rings that spread with the music.
        float bands = t.edge / inner * 5.0 - time * 0.4 - kick * 0.6, k = floor(bands), f = fract(bands), a = smoothstep(0.0, max(px / inner * 5.0, 0.02), f);
        vec3 one = hue, two = mix(mix(sky.rgb * 0.5, other, 0.35), sky.rgb, light), x = mod(k, 2.0) < 0.5 ? one : two, y = mod(k, 2.0) < 0.5 ? two : one;
        c = mix(y, x, a); c = mix(c, mix(one, two, 0.5), smoothstep(0.15, 0.5, px / inner * 5.0));
        float bend = 0.55 + 0.75 * max(dot(normalize(vec3(out_ * (f - 0.5) * 1.6, 1.0)), L), 0.0);
        paper = c * (0.72 + 0.34 * bend); c *= bend * (0.9 + 1.0 * loud * (1.0 - t.edge / inner));
        // They come out from under a plate, that has the mark.
        float plate = cover(t.edge - inner * 0.36, px), lip = smoothstep(inner * 0.36 + 0.05, inner * 0.36, t.edge) * plate, dark = smoothstep(inner * 0.36 - 0.09, inner * 0.36, t.edge) * (1.0 - plate);
        c *= 1.0 - 0.55 * dark; paper *= 1.0 - 0.30 * dark;
        c = mix(c, hue * (0.20 + 0.95 * loud) + third * lip * 0.5, plate); paper = mix(paper, mix(sky.rgb, hue, 0.15 + 0.6 * loud) - lip * 0.12, plate);
    }
    if (open_) { vec3 w = far_(z, d); float in_ = style < 0.5 ? 1.0 : 0.0; if (in_ > 0.5) { c = w * (0.7 + 0.3 * smoothstep(rim, rim + 0.12, t.edge)); paper = w; } }

    // The mark: cut in, with an edge that catches the light.
    if (!open_ || style > 0.5) {
        float big = size * (sides < 4.5 ? 0.50 : 0.46) * (style > 0.5 && style < 1.5 ? 0.80 : 1.0) * (style > 1.5 && style < 2.5 ? 0.62 : 1.0);
        vec2 s = sign_(t.at, big, px); float on = (1.0 - smoothstep(0.10, 0.45, px)) * (1.0 - bare);
        vec3 k = mix(mix(third, vec3(1.0), 0.25) * (1.15 + 0.9 * kick * t.name.x), mix(ink.rgb, third, 0.25), light);
        c = mix(c, k, s.x * on); paper = mix(paper, k, s.x * on); c += k * s.y * on * (1.0 - s.x) * 0.20 * (1.0 - light);
    }
    vec3 bars = metal * (0.18 + 0.85 * lit) + vec3(1.0) * shine * 0.55, inkbar = mix(ink.rgb, metal, 0.25) * (0.55 + 0.6 * lit) + shine * 0.25;
    c = mix(c, bars, frame); paper = mix(paper, inkbar, frame);
    // A shadow under the bars.
    float under = smoothstep(rim + 0.10, rim, t.edge) * (1.0 - frame) * (0.35 + 0.35 * max(dot(out_, L.xy), 0.0)); c *= 1.0 - under; paper *= 1.0 - under * 0.6;
    // Where tiles are too many to tell apart there is only their light.
    vec3 mean = mix(hue_(first + 1.0 + 2.0 * sin(time * 0.1 + spot.x)), vec3(1.0), 0.15) * (0.75 + 0.8 * bass);
    c = mix(c, mean, blur * 0.85); paper = mix(paper, mix(mean, sky.rgb, 0.3), blur);
    if (leaving >= 0.0) { float hot = smoothstep(0.10, 0.0, t.edge - shrink * (inner + 0.05)) * smoothstep(0.0, 0.05, shrink); vec3 e = mix(other, vec3(1.0), 0.4); c = mix(c, e * 1.5, hot); paper = mix(paper, e, hot); }
    // The wave of a click.
    float w = exp(-pow((length(spot) - wave * 1.6) * 5.0, 2.0)) * exp(-wave * 1.1); c += mix(hue, vec3(1.0), 0.4) * w * 0.9; paper = mix(paper, third, w * 0.7);
    FRAGCOLOR = vec4(mix(c, paper, light), whole);
}
