VARYING vec3 dir;

const float FLOOR = -9.6;

// Whole numbers: a hash made of sines differs from pixel to pixel on Apple GPUs.
uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash(vec2 p) { ivec2 i = ivec2(floor(p * 64.0 + 0.5)); return float(scramble(uint(i.x) + scramble(uint(i.y) + 0x3c6ef372u)) >> 8) / 16777216.0; }
float noise(vec2 p)
{
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(i), hash(i + vec2(1, 0)), f.x), mix(hash(i + vec2(0, 1)), hash(i + vec2(1, 1)), f.x), f.y);
}
// Noise that `time` moves, blended into its start in the last seconds before the clock starts over at LAP.
const float LAP = 6283.1853;    // scene.loop
float flow(vec2 p, vec2 way)
{
    float n = noise(p + way * time);
    return time > LAP - 6.0 ? mix(n, noise(p + way * (time - LAP)), smoothstep(LAP - 6.0, LAP, time)) : n;
}

float join(float a, float b, float k)
{
    float h = max(k - abs(a - b), 0.0) / k;
    return min(a, b) - h * h * k * 0.25;
}

// Accumulates squared outer distance and negative inner distance across boxes with zero per-box sqrt or branches.
void accBox(vec2 p, vec2 a, vec2 b, inout float out2, inout float in1)
{
    vec2 d = abs(p - (a + b) * 0.5) - (b - a) * 0.5;
    vec2 u = max(d, 0.0);
    out2 = min(out2, dot(u, u));
    in1 = min(in1, max(d.x, d.y));
}

// The mark's thirteen strokes, one unit per cell and centered (1 sqrt instead of 13, algebraically identical).
float strokes(vec2 p)
{
    p = vec2(p.x + 7.5, 7.5 - p.y);
    float out2 = 1e9, in1 = 0.0;
    accBox(p, vec2(0.0, 0.0), vec2(15.0, 1.0), out2, in1);
    accBox(p, vec2(0.0, 0.0), vec2(1.0, 15.0), out2, in1);
    accBox(p, vec2(14.0, 0.0), vec2(15.0, 15.0), out2, in1);
    accBox(p, vec2(0.0, 14.0), vec2(8.0, 15.0), out2, in1);
    accBox(p, vec2(9.0, 14.0), vec2(15.0, 15.0), out2, in1);
    accBox(p, vec2(7.0, 0.0), vec2(8.0, 3.0), out2, in1);
    accBox(p, vec2(2.0, 2.0), vec2(8.0, 3.0), out2, in1);
    accBox(p, vec2(11.0, 2.0), vec2(13.0, 3.0), out2, in1);
    accBox(p, vec2(2.0, 2.0), vec2(3.0, 13.0), out2, in1);
    accBox(p, vec2(12.0, 2.0), vec2(13.0, 13.0), out2, in1);
    accBox(p, vec2(0.0, 7.0), vec2(3.0, 8.0), out2, in1);
    accBox(p, vec2(2.0, 12.0), vec2(13.0, 13.0), out2, in1);
    accBox(p, vec2(7.0, 12.0), vec2(8.0, 15.0), out2, in1);
    return sqrt(out2) + in1;
}

float balls(vec3 p)
{
    float d = length(p - drop0.xyz) - drop0.w;
    d = join(d, length(p - drop1.xyz) - drop1.w, 1.5);
    d = join(d, length(p - drop2.xyz) - drop2.w, 1.5);
    d = join(d, length(p - drop3.xyz) - drop3.w, 1.5);
    d = join(d, length(p - drop4.xyz) - drop4.w, 1.5);
    d = join(d, length(p - drop5.xyz) - drop5.w, 1.5);
    d = join(d, length(p - drop6.xyz) - drop6.w, 1.5);
    d = join(d, length(p - drop7.xyz) - drop7.w, 1.5);
    return join(d, length(p - drop8.xyz) - drop8.w, 1.5);
}

// `fine` takes the strokes from their equation instead of the texture.
float metal(vec3 p, bool fine)
{
    float b = balls(p);
    // Nothing of the mark is outside this slab; m >= away + 0.36 everywhere outside it.
    vec3 slab = abs(p) - vec3(8.6, 8.6, 1.9);
    vec3 outSlab = max(slab, 0.0);
    float away2 = dot(outSlab, outSlab);
    if (!fine && away2 > 1.44) return min(b, sqrt(away2));
    if (away2 > 0.0 && away2 > (b + 1.1) * max(b + 1.1, 0.0)) return b;
    float thin = 0.47 - melt * 1.3;
    vec3 q = p;
    float soft = 0.05 + melt * 0.7 + mid * 0.28;
    // It swells with the bass in the middle and the treble at the sides.
    float side = abs(p.x) / 7.5;
    thin += mix(mix(bass, mid, min(side * 1.6, 1.0)), treble, smoothstep(0.55, 1.0, side)) * 0.40 * (0.55 + 0.45 * sin(p.y * 1.4 - time * 5.0));
    q.x += sin(p.y * 0.9 + time * 1.3) * 0.16 * soft + sin(p.y * 2.3 - time * 1.9) * 0.10 * soft;
    q.y += sin(p.x * 1.1 - time * 1.1) * 0.2 * soft;
    float flat_ = fine ? strokes(q.xy) : (texture(field, q.xy / 25.0 + 0.5).r - 0.5) * 8.0;
    vec2 w = vec2(flat_ + 0.44, abs(q.z + sin(q.x * 0.6 + q.y * 0.5 + time * 0.9) * 0.22) - 0.42);
    float m = min(max(w.x, w.y), 0.0) + length(max(w, 0.0)) - thin;
    return join(m, b, 1.25);
}

vec3 normalAt(vec3 p)
{
    const vec2 e = vec2(0.012, -0.012);
    return normalize(e.xyy * metal(p + e.xyy, true) + e.yyx * metal(p + e.yyx, true)
                   + e.yxy * metal(p + e.yxy, true) + e.xxx * metal(p + e.xxx, true));
}

// The studio the metal stands in: soft boxes in the theme's colors.
vec3 studio(vec3 d)
{
    float around = atan(d.x, d.z);
    vec3 dark = mix(sky.rgb * 0.25, sky.rgb * 1.4 + mix(hueA.rgb, ink.rgb, 0.4) * 0.30, smoothstep(-0.3, 0.9, d.y));
    vec3 pale = mix(ink.rgb * 0.35, vec3(1.15), smoothstep(-0.35, 0.12, d.y));
    pale *= 1.0 - 0.55 * smoothstep(0.18, 0.02, abs(d.y - 0.34)) - 0.45 * smoothstep(0.16, 0.02, abs(d.y - 0.72));
    vec3 c = mix(dark, pale, light);
    float top = smoothstep(0.55, 0.75, d.y) * (0.6 + 0.4 * sin(d.x * 9.0 + time * 0.3));
    float left = smoothstep(0.16, 0.05, abs(around - 1.1 - sin(time * 0.17) * 0.4)) * smoothstep(0.75, 0.55, abs(d.y - 0.1));
    float right = smoothstep(0.26, 0.10, abs(around + 1.3 + sin(time * 0.13) * 0.3)) * smoothstep(0.75, 0.55, abs(d.y - 0.1));
    float back = smoothstep(0.35, 0.15, abs(abs(around) - 2.6)) * smoothstep(0.55, 0.35, abs(d.y - 0.25));
    float horizon = exp(-abs(d.y + 0.04) * 13.0);
    vec3 lamps = hueA.rgb * (left * 4.4 + horizon * 1.1) + hueB.rgb * right * 4.0 + hueC.rgb * back * 2.6
               + mix(ink.rgb, hueD.rgb, 0.25) * top * 2.6;
    c += lamps * (1.0 - light);
    return mix(c, c * mix(vec3(1.0), lamps * 0.6, 0.8), light * clamp(left + right + back + horizon * 0.5, 0.0, 1.0));
}

// Behind it all: none of the lamps, only their light on the haze.
vec3 backdrop(vec3 d)
{
    vec3 hue = mix(hueB.rgb, hueA.rgb, 0.5 + 0.5 * sin(atan(d.x, d.z) * 2.0 + time * 0.1));
    float low = exp(-abs(d.y) * 5.0);
    vec3 c = sky.rgb * mix(0.45, 0.9, low) + hue * (low * 0.20 + exp(-dot(d.xy, d.xy) * 3.0) * 0.05);
    return mix(c, sky.rgb * mix(0.80, 0.97, low) * mix(vec3(1.0), hue * 0.5 + 0.62, 0.16 + 0.3 * low), light);
}

vec3 shade(vec3 p, vec3 v)
{
    vec3 n = normalAt(p), r = reflect(v, n);
    float facing = max(dot(n, -v), 0.0);
    float o = 1.0 - facing, o2 = o * o;
    float fres = 0.62 + 0.38 * (o2 * o2);
    vec3 c = studio(r) * fres;
    // What the metal sees of itself: its inner sides are darker.
    float hollow = clamp(0.35 + metal(p + r * 1.1, false) * 0.75, 0.0, 1.0);
    c *= mix(0.35, 1.0, hollow);
    // The colors run through it with its height.
    float up = clamp(p.y / 15.0 + 0.5, 0.0, 1.0);
    vec3 hue = mix(mix(hueC.rgb, hueA.rgb, smoothstep(0.0, 0.6, up)), hueB.rgb, smoothstep(0.6, 1.0, up));
    c = mix(c, c * hue * mix(2.0, 1.35, light), mix(0.38, 0.75, light));
    c *= mix(1.75, 1.0, light);
    c += hue * (0.16 + splash * 0.55) * (1.0 - light) * (0.4 + o2);
    return c;
}

// Distance to the metal along a ray, or -1.
// Rejects rays missing the tight per-frame AABB and stops at boxFar while preserving the exact sphere entry t0.
float march(vec3 o, vec3 v, int most, float reach)
{
    vec3 safeV = mix(v, vec3(1e-6), lessThan(abs(v), vec3(1e-6)));
    vec3 invV = 1.0 / safeV;
    vec3 t0 = (boxMin - o) * invV, t1 = (boxMax - o) * invV;
    vec3 tNear3 = min(t0, t1), tFar3 = max(t0, t1);
    float boxNear = max(max(tNear3.x, tNear3.y), max(tNear3.z, 0.0));
    float boxFar = min(min(tFar3.x, tFar3.y), min(tFar3.z, reach));
    if (boxNear >= boxFar) return -1.0;

    float b = dot(o, v), c = dot(o, o) - 196.0;
    if (c > 0.0 && b >= 0.0) return -1.0;
    float h = b * b - c;
    if (h < 0.0) return -1.0;
    h = sqrt(h);
    float t = max(-b - h, 0.0), end = min(boxFar, -b + h);
    for (int i = 0; i < most && t < end; ++i) {
        float d = metal(o + v * t, false);
        if (d < 0.012 + t * 0.0004) return t;
        t += d * 0.9;
    }
    return -1.0;
}

void MAIN()
{
    vec3 v = normalize(dir), o = CAMERA_POSITION;
    float ground = v.y < -0.001 ? (FLOOR - o.y) / v.y : 1e4;
    float t = march(o, v, steps, ground);
    vec3 col;
    if (t >= 0.0) {
        col = shade(o + v * t, v);
    } else if (ground < 170.0) {
        // The pool: rings from the drops nearest to it (fades to 0 at ground >= 170).
        vec3 p = o + v * ground;
        vec2 slope = vec2(flow(p.xz * 0.35, vec2(0.22)), flow(p.xz * 0.35 + 9.0, vec2(-0.19))) - 0.5;
        slope *= 0.05;
        float d2 = dot(p.xz, p.xz), d = sqrt(d2);
        slope += p.xz / max(d, 0.1) * sin(d * 1.7 - time * 3.2) * exp(-d * 0.12) * (0.018 + splash * 0.09 + melt * 0.03);
        slope *= exp(-ground * 0.018);
        vec3 r = reflect(v, normalize(vec3(slope.x, 1.0, slope.y)));
        float back = mirror > 0 ? march(p, r, mirror, 60.0) : -1.0;
        float ov = 1.0 - max(-v.y, 0.0), ov2 = ov * ov;
        float fres = 0.55 + 0.45 * (ov2 * ov2);
        vec3 seen = back >= 0.0 ? shade(p + r * back, r) : backdrop(r);
        col = mix(sky.rgb * 0.35, sky.rgb * 0.30, light) + seen * fres * mix(0.95, 0.75, light);
        col += hueA.rgb * exp(-d2 * 0.012) * mix(0.14, 0.0, light) * (1.0 + splash * 2.0);
        col = mix(col, backdrop(vec3(v.x, 0.0, v.z)), smoothstep(30.0, 170.0, ground));
    } else if (ground < 220.0) {
        col = backdrop(vec3(v.x, 0.0, v.z));
    } else {
        col = backdrop(v);
    }
    FRAGCOLOR = vec4(col, 1.0);
}
