VARYING vec2 spot;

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
    n = mod(n + first, 6.0); int i = int(n);
    vec3 all[7] = vec3[7](hueR.rgb, hueY.rgb, hueG.rgb, hueC.rgb, hueB.rgb, hueM.rgb, hueR.rgb);
    return deep_(mix(all[i], all[i + 1], smoothstep(0.3, 0.7, n - float(i))));
}
float cover(float d, float px) { return clamp(d / px + 0.5, 0.0, 1.0); }

void MAIN()
{
    // The new time spreads from where its mark comes in.
    float far = length(spot), rim = far - front * length(vec2(aspect, 1.0)) * 1.08;
    if (moving > 0.5 && (rim < 0.0) != (side_ > 0.5)) discard;

    vec2 q = spot + sway; float px = grain, r = length(q), x, n, w, l; vec3 c;
    if (room < 0.5) {               // The rings of a tree: a year each, some better than others.
        float a = atan(q.y, q.x); x = r * 5.2 - time * 0.10 + 0.10 * sin(a * 3.0 + r * 2.0) + 0.05 * sin(a * 7.0 - r * 5.0); n = floor(x); x -= n; w = px * 6.0; l = heard(clamp(r * 0.55, 0.0, 1.0));
        c = mix(hue_(3.0 + mod(n + 5.0, 3.0)), hue_(3.0 + mod(n, 3.0)), cover(x, w)) * (0.22 + 0.34 * x + 0.75 * l);
    } else if (room < 1.5) {        // A sun that sets for ever.
        vec2 o = q - vec2(0.0, 0.08); float d = 0.82 - length(o), stripe = fract(o.y * 7.0 + time * 0.10), thick = clamp(0.62 - o.y * 0.75, 0.0, 0.92); l = heard(clamp(0.5 - o.y * 0.6, 0.0, 1.0));
        c = mix(hue_(3.0) * 0.16, hue_(4.0) * 0.55, clamp(0.5 - q.y * 0.55, 0.0, 1.0)); vec3 sun = mix(hue_(1.0), hue_(0.0), clamp(0.5 - o.y * 0.6, 0.0, 1.0)) * (0.62 + 0.7 * l);
        c = mix(c, sun, cover(d, px) * cover(abs(stripe - 0.5) - thick * 0.5 + 0.02, px * 7.0)); c += hue_(0.0) * 0.28 * exp(-max(-d, 0.0) * 4.0) * (0.6 + kick);
    } else if (room < 2.5) {        // Streaks, as things look to whoever goes fast.
        float a = atan(q.y, q.x) * 11.140846, k = floor(a); x = a - k; k = mod(k, 70.0); float h = fract(sin(k * 12.9898 + 4.0) * 43758.5453); l = heard(h);
        float at_ = fract(log(max(r, 0.01)) * 0.55 - time * (0.10 + 0.20 * floor(h * 4.0) * 0.25) + h * 7.0); w = px * 11.0 / max(r, 0.03);
        c = hue_(3.0) * (0.20 + 0.16 * r); c = mix(c, hue_(3.0 + floor(h * 3.0)) * (0.55 + 1.1 * l), cover(0.40 - abs(x - 0.5), w) * smoothstep(0.0, 0.35, at_) * step(at_, 0.75) * smoothstep(0.05, 0.4, r));
    } else {                        // Blocks of days, some gone.
        vec2 g = q * vec2(3.2, 4.4) + vec2(time * 0.06, 0.0); g.x += 0.5 * mod(floor(g.y), 2.0); vec2 k = floor(g), f = min(g - k, 1.0 - g + k); float h = fract(sin(mod(k.x, 64.0) * 12.9898 + k.y * 78.233) * 43758.5453); l = heard(h);
        x = min(cover(f.x - 0.03, px * 3.2), cover(f.y - 0.04, px * 4.4)); c = mix(hue_(3.0) * 0.12, hue_(3.0 + floor(h * 3.0)) * (0.26 + 0.22 * h + 0.85 * l), x);
    }
    c *= 1.0 - 0.35 * smoothstep(1.0, 0.1, r);
    float high = max(c.r, max(c.g, c.b)), gray_ = 1.0 - smoothstep(0.02, 0.20, high - min(c.r, min(c.g, c.b)));
    c = mix(c, mix(c / max(high, 0.45), sky.rgb, 0.42 + 0.30 * gray_), light);
    if (moving > 0.5) c = mix(c, mix(hue_(1.0), vec3(1.0), 0.6) * mix(1.7, 1.0, light), exp(-abs(rim) * 22.0) * smoothstep(0.0, 0.05, front));
    FRAGCOLOR = vec4(c, 1.0);
}
