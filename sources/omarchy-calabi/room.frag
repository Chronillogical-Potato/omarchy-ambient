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
    // The new room is in a square that grows out of the mark.
    float far = max(abs(spot.x), abs(spot.y)), rim = far - front * max(aspect, 1.0) * 1.05;
    if (moving > 0.5 && (rim < 0.0) != (side_ > 0.5)) discard;

    vec2 q = spot * 1.0 + sway; float px = grain, m = max(abs(q.x), abs(q.y)), r = length(q), x, n, w, l; vec3 c;
    if (room < 0.5) {               // Frames in frames, each with its gap, as the mark has.
        x = log(max(m, 0.02)) * 2.6 - time * 0.12; n = floor(x); x -= n; w = px * 2.6 / max(m, 0.02);
        float k = mod(n, 4.0); vec2 d = k < 0.5 ? vec2(0.0, 1.0) : k < 1.5 ? vec2(1.0, 0.0) : k < 2.5 ? vec2(0.0, -1.0) : vec2(-1.0, 0.0);
        float gap = m - dot(q, d) > 1e-5 ? 1.0 : abs(dot(q, vec2(d.y, -d.x))) - m * 0.10, line = min(cover(x - 0.42, w), cover(gap, px)); l = heard(mod(n + 160.0, 16.0) / 15.0);
        c = mix(hue_(3.0) * (0.16 + 0.12 * x), hue_(4.0 + mod(n, 2.0)) * (0.50 + 1.0 * l), line);
    } else if (room < 1.5) {        // A fan, square.
        float a = atan(q.y, q.x) * 3.8197186 + time * 0.06; n = floor(a); x = a - n; w = px * 4.0 / max(r, 0.04); n = mod(n, 24.0); l = heard(abs(n - 12.0) / 12.0);
        c = mix(hue_(3.0) * 0.30, hue_(4.0) * (0.55 + 1.0 * l), mod(n, 2.0) < 0.5 ? min(cover(x, w), cover(1.0 - x, w)) : 0.0);
    } else if (room < 2.5) {        // Squares that swell, as large as what they hear.
        vec2 g = q * 7.5, k = floor(g), f = abs(g - k - 0.5); n = max(abs(k.x + 0.5), abs(k.y + 0.5)); l = heard(clamp(n / 13.0, 0.0, 1.0));
        float size = 0.17 + 0.09 * sin(n * 0.9 - time * 0.8) + 0.24 * l; x = cover(size - max(f.x, f.y), px * 7.5);
        c = mix(hue_(4.0) * (0.24 + 0.10 * q.y), hue_(3.0 + mod(floor(n), 3.0)) * (0.62 + 0.9 * l), x);
    } else {                        // Broad ribbons, crosswise.
        x = (q.x + q.y) * 1.7 + 0.18 * sin((q.x - q.y) * 2.2 + time * 0.21) + time * 0.03; n = floor(x); x -= n; w = px * 2.6; l = heard(fract(n * 0.381966));
        c = mix(hue_(3.0 + mod(n + 5.0, 6.0) * 0.5), hue_(3.0 + mod(n, 6.0) * 0.5), cover(x, w)) * (0.28 + 0.42 * x + 0.7 * l);
    }
    // The shape has its shadow on it, so it stands out.
    c *= 1.0 - 0.60 * smoothstep(1.05, 0.15, length(spot + vec2(-0.05, 0.08)));
    float high = max(c.r, max(c.g, c.b)), gray_ = 1.0 - smoothstep(0.02, 0.20, high - min(c.r, min(c.g, c.b)));
    c = mix(c, mix(c / max(high, 0.45), sky.rgb, 0.42 + 0.30 * gray_) * (1.0 - 0.22 * smoothstep(1.0, 0.2, length(spot + vec2(-0.05, 0.08)))), light);
    if (moving > 0.5) c = mix(c, mix(hue_(1.0), vec3(1.0), 0.6) * mix(1.7, 1.0, light), exp(-abs(rim) * 22.0) * smoothstep(0.0, 0.05, front));
    FRAGCOLOR = vec4(c, 1.0);
}
