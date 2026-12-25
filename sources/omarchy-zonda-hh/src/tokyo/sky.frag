VARYING vec3 way;

@common
// The town on the horizon in two rows, with the tall needle among it. a is a turn around
// the horizon, e the height over it.
vec4 town(float a, float e, float soft)
{
    vec3 col = vec3(0.0);
    float cover = 0.0, part = fract(a / 6.2831853);
    vec3 haze = heaven(vec3(cos(a), 0.04, sin(a)));
    for (int i = 0; i < 2; ++i) {
        float many = i == 0 ? 448.0 : 320.0, u = part * many, id = floor(u), x = abs(fract(u) - 0.5);
        vec4 h = corners(vec2(id, 5.0 + floor(id / 64.0) * 3.0 + float(i) * 31.0));
        float tall = 0.012 + (i == 0 ? 0.085 : 0.060) * h.x * h.x + heard(mod(id, 16.0) / 15.0) * 0.010 * h.y, px = soft * many * 0.16;
        float in_ = smoothstep(px, -px, x - 0.30 - 0.19 * h.y) * smoothstep(soft, -soft, e - tall);
        if (in_ <= 0.0) continue;
        vec2 g = vec2((fract(u) - 0.5) * 9.0, e * many * 1.5);
        float lamp = step(0.62, corners(floor(g) + vec2(id * 13.0, 9.0)).x) * smoothstep(0.55, 0.22, soft * many * 1.5);
        vec3 c = mix(sky.rgb * 0.24 + hueA.rgb * 0.010, mix(sky.rgb, hueA.rgb, 0.25) * 0.62, light) + mix(mix(hueD.rgb, vec3(1.0, 0.85, 0.6), 0.5), gas(pick(floor(h.z * 4.0))), 0.35) * lamp * mix(0.26, 0.06, light);
        c = mix(c, haze, (i == 0 ? 0.50 : 0.18) + 0.3 * exp(-e * 45.0));
        col = mix(col, c, in_); cover = max(cover, in_);
    }
    // The needle, three legs run together into a mast with two rings.
    float n = abs(a - 0.235), wide_ = 0.0100 * pow(max(1.0 - e / 0.40, 0.0), 0.75) + 0.0012 + 0.0065 * smoothstep(0.008, 0.004, abs(e - 0.235)) + 0.0045 * smoothstep(0.006, 0.003, abs(e - 0.292));
    if (n < 0.03 && e < 0.42) {
        float in_ = smoothstep(soft, -soft, n - wide_), web = 0.55 + 0.45 * sin(e * 900.0 + a * 700.0) * smoothstep(0.004, 0.001, soft);
        vec3 tube = gas(mix(hueC.rgb, hueB.rgb, 0.5 + 0.5 * sin(time * 0.2)));
        vec3 c = mix(sky.rgb * 0.3, sky.rgb * 0.8, light) + tube * (0.30 * web + 0.9 * pow(0.5 + 0.5 * sin(e * 26.0 - time * 1.4), 8.0) + step(0.0062, wide_ - 0.0100 * pow(max(1.0 - e / 0.40, 0.0), 0.75)) * 0.6);
        col = mix(col, c, in_ * (1.0 - cover)); cover = max(cover, in_);
    }
    return vec4(col, cover);
}
// Fuji, far behind it: how high its slope is at x turns from its middle.
float fuji(float x) { x = abs(x) / 0.52; return x > 1.0 ? 0.0 : 0.225 * min(pow(1.0 - x, 2.1) * 1.22, 1.0 + 0.012 * sin(x * 120.0)); }
/*S*/// The streets below the road: a grid of lamps, and cars that go along them.
vec3 streets(vec3 d, float fine_)
{
    float far = (CAMERA_POSITION.y + 34.0 + rise.x) / max(-d.y, 1e-3);
    vec2 p = vec2(gone.x, gone.y) + d.xz * far, g = abs(fract(p / vec2(48.0, 40.0)) - 0.5) * vec2(48.0, 40.0);
    float w = 1.2 + far * fine_ * 2.0, blocks = corners(floor(p / vec2(48.0, 40.0))).x;
    vec3 c = mix(sky.rgb * 0.16, sky.rgb * 0.50, light), a = gas(mix(hueD.rgb, hueF.rgb, 0.3)), b = gas(mix(hueB.rgb, hueA.rgb, blocks));
    c += (a * exp(-g.x * g.x / (w * w * 9.0)) * (0.35 + 0.65 * step(0.6, fract(p.y / 11.0 - time * 0.8))) + b * exp(-g.y * g.y / (w * w * 9.0)) * 0.7) * mix(0.30, 0.10, light) * min(1.0, 2.0 / w);
    c += b * 0.05 * blocks * mix(1.0, 0.3, light);
    return mix(c, heaven(vec3(d.x, 0.03, d.z)), smoothstep(150.0, 900.0, far));
}
/*s*/void MAIN()
{
    // The road turns and climbs, so the world turns around it.
    vec3 d = normalize(way), col;
    float soft = fwidth(d.y) + 1e-5, turned_ = atan(here.z), c = cos(turned_), s = sin(turned_);
    d = normalize(vec3(d.x * c - d.z * s, d.y + rise.y * d.x, d.z * c + d.x * s));
/*M*/    // The wet road shows the sky that is over it.
    d.y = abs(d.y);
/*m*/    float a = atan(d.z, d.x), fine_ = fwidth(d.y);
/*S*/    if (d.y < -soft) { FRAGCOLOR = vec4(streets(d, fine_), 1.0); return; }
/*s*/    float e = max(d.y, 0.0), f = a + 0.07, m = fuji(f), near = 0.5 + 0.5 * cos(f);
    vec4 t = e < 0.42 ? town(a, e, soft) : vec4(0.0);
    col = t.rgb;
    if (t.a < 0.999) {
        // Low clouds, lit from below by the town.
        float cloud = d.y < 0.75 ? lapnoise(vec2(a / 6.2831853 * 64.0 + time * 0.01, e * 13.0), 64.0) * 0.6 + lapnoise(vec2(a / 6.2831853 * 192.0 - time * 0.02, e * 34.0 + 9.0), 192.0) * 0.4 : 0.5;
        vec3 air = heaven(d);
        air = mix(air, mix(air * 0.7, mix(hueB.rgb, hueA.rgb, 0.5 + 0.5 * sin(a * 2.0)) * 0.36, 0.55), smoothstep(0.42, 0.80, cloud) * exp(-e * 2.4) * mix(0.75, 0.25, light));
        // A great moon stands behind the mountain.
        vec2 q = vec2(f + 0.20, e - 0.25) / 0.085;
        float r = length(q), g = soft / 0.105;
        air += mix(hueD.rgb, vec3(1.0, 0.88, 0.76), 0.65) * (smoothstep(1.0 + g, 1.0 - g, r) * (0.62 + 0.14 * cloud) + exp(-max(r - 1.0, 0.0) * 1.9) * 0.10) * mix(0.95, 0.30, light);
        if (e < m + soft) {
            // Snow down to a ragged line, and the haze of the plain around its foot.
            float fan = f / (0.27 - e), ridge = noise(vec2(fan * 7.0 + 40.0, e * 9.0)) * 0.65 + noise(vec2(fan * 19.0 + 80.0, e * 16.0)) * 0.35, line_ = 0.088 + 0.075 * ridge;
            vec3 rock = mix(sky.rgb * 0.42 + hueA.rgb * 0.030, mix(sky.rgb, hueA.rgb, 0.32) * 0.78, light), snow = mix(mix(sky.rgb, vec3(0.80, 0.86, 1.0), 0.62) * 0.62, vec3(0.97), light) * (0.74 + 0.40 * ridge) * mix(1.0, 0.66, smoothstep(-0.03, 0.05, f + 0.05 * (ridge - 0.5)));
            vec3 hill = mix(rock * (0.8 + 0.4 * ridge), snow, smoothstep(-0.004, 0.012, e - line_));
            air = mix(air, mix(hill, heaven(vec3(d.x, 0.04, d.z)), exp(-e * 17.0) * 0.8), smoothstep(-soft, soft, m - e));
        }
        col = mix(air, t.rgb, t.a);
    }
    // The glow of the town in the haze.
    col += mix(gas(pick(1.0)), gas(pick(0.0)), 0.5 + 0.5 * sin(a * 2.0)) * exp(-e * 16.0) * mix(0.12, 0.02, light) * (1.0 + 0.9 * bass);
/*S*/    if (d.y < soft) col = mix(streets(vec3(d.x, min(d.y, -1e-3), d.z), fine_), col, smoothstep(-soft, soft, d.y));
/*s*/    FRAGCOLOR = vec4(col, 1.0);
}
