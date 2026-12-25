VARYING vec3 way;

@common
/*S*/// Height and slope of a smooth noise.
vec3 swell(vec2 p)
{
    vec2 i = floor(p), f = fract(p), u = f * f * (3.0 - 2.0 * f), du = 6.0 * f * (1.0 - f);
    vec4 h = corners(i);
    float a = h.x, b = h.y, c = h.z, d = h.w;
    return vec3(a + (b - a) * u.x + (c - a) * u.y + (a - b - c + d) * u.x * u.y, du * (vec2(b - a, c - a) + (a - b - c + d) * u.yx));
}
/*s*//*R*/// The city along the shore: three rows of towers all the way around, as tall as
// the music makes them. a is a turn around the horizon, e the height over it.
vec4 city(float a, float e, float soft)
{
    vec3 col = vec3(0.0);
    float cover = 0.0, part = fract(a / 6.2831853);
    float district = 0.30 + 0.70 * pow(0.5 + 0.5 * sin(part * 6.2831853 * 3.0 + 0.6), 2.0);
    vec3 haze = heaven(vec3(cos(a), 0.03, sin(a)));
    for (int i = 0; i < 3; ++i) {
        float t = float(i) * 0.5, many = i == 0 ? 420.0 : i == 1 ? 300.0 : 210.0, u = part * many, id = floor(u), x = abs(fract(u) - 0.5);
        float h1 = hash2(vec2(id, 11.0 + float(i))), h2 = fract(h1 * 57.3), h3 = fract(h1 * 211.7);
        float tall = (0.010 + 0.085 * h1 * h1 * h1 * (1.25 - 0.40 * t)) * district + 0.004;
        tall += heard(mod(id, 16.0) / 15.0) * 0.030 * district * (0.4 + 0.6 * h2);
        float wide = 0.32 + 0.17 * h2, px = soft * many * 0.16;
        // Some step in near the top.
        if (h3 > 0.55 && e > tall * 0.72) wide *= 0.62;
        float in_ = smoothstep(px, -px, x - wide) * smoothstep(soft, -soft, e - tall);
        if (in_ <= 0.0) continue;
        vec3 tube = gas(pick(floor(h2 * 4.0))), body_ = mix(sky.rgb * 0.30 + hueA.rgb * 0.012, mix(sky.rgb, hueA.rgb, 0.30) * 0.62, light);
        vec2 g = vec2((fract(u) - 0.5) * 11.0, e * many * 1.75), w = abs(fract(g) - 0.5);
        float lamp = step(hash2(floor(g) + vec2(id * 13.0, float(i) * 7.0)), 0.30) * step(max(w.x, w.y), 0.30) * smoothstep(1.1, 0.5, soft * many * 1.75);
        vec3 c = body_ + mix(mix(hueD.rgb, vec3(1.0, 0.85, 0.6), 0.5), tube, 0.45) * lamp * mix(0.62, 0.10, light);
        // A tube along the edges of some, and one that climbs with the music.
        float line_ = max(smoothstep(px * 1.4 + 0.02, 0.0, abs(x - wide)), smoothstep(soft * 1.6 + 0.0004, 0.0, abs(e - tall)));
        c += tube * line_ * step(0.40, h3) * mix(1.25, 0.55, light) * (0.6 + 0.8 * bass);
        c += tube * step(x, 0.05) * step(h3, 0.25) * step(e, tall * (0.25 + 0.75 * heard(h2))) * mix(1.1, 0.5, light);
        c = mix(c, haze, (1.0 - t) * mix(0.45, 0.62, light));
        col = mix(col, c, in_); cover = max(cover, in_);
    }
    return vec4(col, cover);
}
/*r*//*V*/// How far p is above the outline of a gable with its foot at (0, y).
float gable(vec2 p, float y, float wide, float tall) { return max((p.y - y) / tall + abs(p.x) / wide - 1.0, (y - p.y) / tall); }
// Halls and stave churches along the shore, in two rows, with fire in their windows. The
// music lights beacons on some. a is a turn around the horizon, e the height over it.
vec4 city(float a, float e, float soft)
{
    vec3 col = vec3(0.0);
    float cover = 0.0, part = fract(a / 6.2831853), district = smoothstep(0.35, 0.75, 0.5 + 0.5 * sin(part * 6.2831853 * 5.0 + 0.6));
    vec3 haze = heaven(vec3(cos(a), 0.03, sin(a)));
    for (int i = 0; i < 2; ++i) {
        float many = i == 0 ? 168.0 : 112.0, u = part * many, id = floor(u), x = fract(u) - 0.5, h1 = hash2(vec2(id, 11.0 + float(i))), h2 = fract(h1 * 57.3), h3 = fract(h1 * 211.7);
        if (h3 > 0.35 + 0.65 * district) continue;
        // In units of the house: as wide as one place, y to the same scale.
        float unit_ = 6.2831853 / many;
        vec2 p = vec2(x, e / unit_);
        float px = soft / unit_ + 0.004, tall = 0.45 + 0.30 * h1, d;
        if (h2 > 0.62) {
            // A stave church: roof over roof, each smaller.
            d = min(gable(p, 0.10, 0.40, 0.42), max(abs(p.x) - 0.30, p.y - 0.16));
            d = min(d, min(gable(p, 0.40, 0.27, 0.40), max(abs(p.x) - 0.17, p.y - 0.46)));
            d = min(d, min(gable(p, 0.72, 0.16, 0.62), max(abs(p.x) - 0.09, p.y - 0.76)));
            tall = 1.34;
        } else {
            // A long hall with a bent ridge.
            float ridge = tall * (0.80 + 0.55 * x * x);
            d = max(p.y - ridge + 1.6 * max(abs(p.x) - 0.34, 0.0) , abs(p.x) - 0.47);
        }
        // Crossed boards where the gable ends.
        vec2 q = vec2(abs(p.x), p.y - tall * (h2 > 0.62 ? 1.0 : 0.80));
        d = min(d, max(abs(q.x - q.y * 0.55) - 0.010, max(-q.y - 0.05, q.y - 0.11)));
        float in_ = smoothstep(px, -px, d);
        vec3 fire = mix(mix(hueD.rgb, hueF.rgb, 0.35), vec3(1.0, 0.62, 0.25), 0.5);
        // A beacon beside it, as high as its note.
        float loud = heard(mod(id, 16.0) / 15.0), beam = h3 < 0.22 ? exp(-abs(x - 0.42) * 26.0 / (1.0 + p.y)) * exp(-p.y / (0.15 + 1.6 * loud)) : 0.0;
        col += fire * beam * mix(0.9, 0.35, light) * (1.0 - cover);
        if (in_ > 0.0) {
            vec3 c = mix(sky.rgb * 0.24 + hueA.rgb * 0.010, mix(sky.rgb, hueA.rgb, 0.25) * 0.50, light);
            // Snow on the roofs, seen as a pale rim, and lit windows below.
            c += mix(sky.rgb, ink.rgb, 0.6) * smoothstep(-0.055, -0.01, d) * mix(0.20, 0.45, light);
            vec2 g = vec2(p.x * 9.0, p.y * 9.0), w = abs(fract(g) - 0.5);
            c += fire * step(p.y, 0.24) * step(abs(p.x), 0.30) * step(hash2(floor(g) + vec2(id * 13.0, float(i))), 0.45) * step(max(w.x * 1.4, w.y), 0.34) * smoothstep(0.30, 0.10, px * 2.0) * mix(1.3, 0.4, light) * (0.8 + 0.5 * bass);
            c = mix(c, haze, (i == 0 ? 0.42 : 0.12) * mix(1.0, 1.3, light));
            col = mix(col, c, in_); cover = max(cover, in_);
        }
        cover = max(cover, min(beam * 0.8, 1.0) * light);
    }
    return vec4(col, cover);
}
/*v*//*S*/vec3 water(vec3 d, vec3 eye, float fine_)
{
    // Where the look meets the sea, far below the road.
    float far = (eye.y + 26.0 + rise.x) / max(-d.y, 1e-4);
    vec2 slope = vec2(0.0);
    // A pixel out there is long and thin: waves smaller than it are not drawn.
    // Waves stand up, so seen from low down they are taller than a flat picture of
    // them: the way out is drawn together.
    float out_ = 16.7 * pow(far, 0.3), print = far * fine_ / max(-d.y, 0.004) * 5.01 * pow(far, -0.7) * 0.55, rough = 0.0, high = 0.0;
    // It lies still for a moment where the way begins again.
    float f = 0.16, tall = (0.95 + 0.9 * wind + 0.6 * bass) * smoothstep(0.0, 500.0, min(gone.x, 60000.0 - gone.x)), all = 0.0;
    mat2 turn = mat2(0.80, 0.60, -0.60, 0.80), back = mat2(1.0);
    // Sideways a wave keeps its true width.
    vec2 ahead = normalize(d.xz), q0 = gone + ahead * out_, q = q0;
    for (int i = 0; i < 6; ++i) {
        float seen = smoothstep(0.9, 0.25, print * f);
        vec3 w = swell(q * f * vec2(1.0, 0.62) + vec2(time * (0.42 + 0.16 * float(i)), time * 0.11 * float(i)));
        // Folded, so that crests are sharp and troughs are round.
        float s = 2.0 * w.x - 1.0, sharp = 1.0 - abs(s);
        if (seen > 0.0) slope += back * (-sign(s) * 2.0 * w.yz * vec2(1.0, 0.62) * f * tall) * seen;
        rough += tall * f * (1.0 - seen);
        high += sharp * sharp * tall; all += tall;
        q = q * turn;
        back = turn * back;
        tall *= 0.50; f *= 1.93;
    }
    high /= all;
    vec3 n = normalize(vec3(-slope.x, 1.0, -slope.y));
    float face = max(dot(n, -d), 0.0), mirror = 0.03 + 0.80 * pow(1.0 - face, 4.0) / (1.0 + rough * 1.6);
    vec3 r = reflect(d, n);
    r.y = abs(r.y) + 0.05 + 0.20 * min(rough, 1.0);
    r = normalize(r);
    vec3 sea = mix(mix(hueC.rgb, hueE.rgb, 0.35), vec3(0.08, 0.22, 0.22), mix(0.45, 0.72, light)), deep = mix(sky.rgb * 0.45 + sea * 0.055, sea * 0.30, light);
    vec3 c = deep + sea * mix(0.10, 0.42, light) * smoothstep(0.32, 0.72, high);
    vec3 above = heaven(r);
    c = mix(c, mix(above, vec3(dot(above, vec3(0.30, 0.59, 0.11))) * mix(vec3(1.0), vec3(0.92, 1.02, 1.0), light), 0.55 * light), clamp(mirror, 0.0, 1.0));
    c += sunshine() * pow(max(dot(r, sun), 0.0), 60.0) * 0.8;
    // Foam where the crests break.
    float fine = smoothstep(0.8, 0.15, print * 3.0);
    if (fine > 0.0) {
        float froth = noise(q0 * 2.3 + time * 0.2) * 0.55 + 0.45 * noise(q0 * vec2(7.0, 5.0) - time * 0.3);
        float foam = smoothstep(0.70, 0.84, high + (froth - 0.62) * 0.75 * fine + 0.05 * wind) * fine;
        c = mix(c, mix(low() * 0.75 + ink.rgb * 0.10, vec3(0.95, 0.98, 0.98), light), foam * mix(0.40, 0.62, light));
    }
    // The city, drawn down over the waves.
    vec4 town = city(atan(d.z, d.x) + slope.y * 0.012, max(0.0, -d.y * 0.62 + slope.x * 0.010 + (high - 0.4) * 0.012), 0.004);
    c += town.rgb * town.a * mix(1.15, 0.25, light) * exp(d.y * 9.0);
    return mix(c, mix(heaven(vec3(d.x, 0.02, d.z)), sea * mix(0.25, 0.7, light), 0.38), smoothstep(500.0, 9000.0, far));
}
/*s*//*R*/// Dry hills behind it, with the light of a tube along each ridge.
vec4 land(float a, float e, float soft)
{
    vec3 col = vec3(0.0);
    float cover = 0.0;
    for (int i = 0; i < 3; ++i) {
        float k = float(i), w = a + 1.7 * k;
        float crest = (0.105 - 0.030 * k) * (0.55 + 0.25 * sin(w * 2.0 + k) + 0.20 * sin(w * 5.0 + 2.0 * k)) + 0.010 * sin(w * 13.0 + k) + 0.005 * sin(w * 29.0) + 0.0022 * sin(w * 71.0 + 3.0 * k);
        float on = smoothstep(soft, -soft, e - crest);
        if (on <= 0.0 && e > crest + 0.03) continue;
        vec3 tube = gas(pick(k + 1.0)), c = mix(sky.rgb * (0.34 - 0.05 * k) + tube * 0.010, mix(sky.rgb, mix(hueD.rgb, hueA.rgb, 0.4), 0.30) * (0.86 - 0.10 * k), light);
        // Lines of equal height, brighter where the hill is near its top.
        float below = crest - e, ring = abs(fract(below * 62.0 / (1.0 + below * 9.0)) - 0.5) * 2.0, thin = soft * 62.0 * 2.2;
        c += tube * smoothstep(1.0 - thin * 1.6, 1.0, ring) * exp(-below * 30.0) * mix(0.34, 0.22, light) * smoothstep(0.75, 0.25, thin);
        col = mix(col, c, on); cover = max(cover, on);
        col += tube * exp(-abs(below) / (soft * 1.2 + 0.0006)) * mix(0.55, 0.30, light) * (0.45 + 0.9 * mid);
        cover = max(cover, exp(-abs(below) / (soft * 1.2 + 0.0006)));
    }
    return vec4(col, cover);
}
// Curtains of light over all of it, that the high notes shake.
vec3 curtains(vec3 d)
{
    float a = atan(d.z, d.x), fold = a / 6.2831853, e = d.y;
    vec3 sum = vec3(0.0);
    for (int i = 0; i < 2; ++i) {
        float k = float(i), foot = 0.17 + 0.10 * k + 0.055 * sin(a * (2.0 + k) + time * 0.07 + 2.0 * k) + 0.022 * sin(a * (7.0 + 2.0 * k) - time * 0.19);
        float up = e - foot;
        if (up <= -0.012) continue;
        float folds = 0.45 + 0.55 * lapnoise(vec2(fold * (164.0 + 56.0 * k) + time * 0.5 + sin(a * 9.0) * 2.0, 3.5 + k), 164.0 + 56.0 * k), reach = 0.10 + 0.16 * lapnoise(vec2(fold * 31.0 + 40.0 * k, time * 0.10), 31.0);
        float veil = smoothstep(-0.012, 0.012, up) * exp(-max(up, 0.0) / reach);
        sum += mix(gas(pick(2.0 + k)), gas(pick(1.0 + 2.0 * k)), clamp(up / 0.3, 0.0, 1.0)) * veil * folds * (0.6 + 0.4 * sin(a * 3.0 + k * 2.0 + time * 0.05));
    }
    return sum * (0.16 + 0.42 * treble + 0.14 * nitro);
}
/*r*//*V*/// The walls of the fjord: steep, with snow down to where it is too steep to hold it.
float crest(float part, float k)
{
    float w = part * 6.2831853, r = 1.0 - abs(2.0 * lapnoise(vec2(part * 23.0 + 7.0 * k, k), 23.0) - 1.0), s = 1.0 - abs(2.0 * lapnoise(vec2(part * 61.0 + 11.0 * k, k + 4.0), 61.0) - 1.0), t = lapnoise(vec2(part * 240.0, k + 9.0), 240.0) * 0.7 + lapnoise(vec2(part * 700.0, k + 2.0), 700.0) * 0.3;
    return (0.30 - 0.11 * k) * (0.30 + 0.42 * r * r + 0.17 * s * s + 0.09 * t) * (0.72 + 0.28 * sin(w * 3.0 + 2.1 * k)) ;
}
vec4 land(float a, float e, float soft)
{
    vec3 col = vec3(0.0);
    float cover = 0.0, part = fract(a / 6.2831853);
    for (int i = 0; i < 2; ++i) {
        float k = float(i), top = crest(part, k), on = smoothstep(soft, -soft, e - top);
        if (on <= 0.0) continue;
        float below = top - e, tilt = (crest(part + 0.0012, k) - top) / 0.0012 * 0.16;
        // Gullies that run down from the ridge, wandering a little.
        float drift = lapnoise(vec2(part * 90.0, below * 9.0 + k * 3.0), 90.0) * 3.0;
        float gully = lapnoise(vec2(part * 520.0 + drift, below * 17.0 + k * 5.0), 520.0), fine = lapnoise(vec2(part * 2200.0 + drift * 2.0, below * 130.0), 2200.0);
        float snow = smoothstep(0.03, -0.09, below - 0.13 * gully) * smoothstep(0.22, 0.52, gully * 0.65 + fine * 0.45);
        vec3 lights = bow(shimmer(here.x, 0.0) + part * 2.0 + 0.3) ;
        vec3 rock = mix(sky.rgb * (0.26 - 0.06 * k) + hueA.rgb * 0.008, mix(sky.rgb, mix(hueA.rgb, vec3(0.30, 0.34, 0.42), 0.6), 0.55) * (0.84 - 0.12 * k), light) * (0.75 + 0.5 * fine);
        // The moon is on one side of each ridge.
        float lit_ = smoothstep(0.6, -0.6, tilt + 0.9 * (gully - 0.5));
        rock *= 0.65 + 0.6 * lit_;
        vec3 white = mix(mix(sky.rgb, ink.rgb, 0.50) * (0.16 + 0.44 * lit_) + lights * 0.07 * (1.0 + 2.0 * mid), vec3(0.93, 0.95, 0.98), light);
        vec3 c = mix(rock, white, snow);
        c += lights * exp(-abs(below) / (soft * 1.5 + 0.0012)) * mix(0.22, 0.05, light) * (0.5 + 0.9 * mid);
        c = mix(c, heaven(vec3(cos(a), 0.04, sin(a))), mix(0.40, 0.55, light) * (1.0 - 0.75 * k) * exp(-e * 5.0) + 0.25 * exp(-e * 40.0));
        col = mix(col, c, on); cover = max(cover, on);
    }
    return vec4(col, cover);
}
// The northern lights over all of it: folded bands with rays that reach high up.
vec3 curtains(vec3 d)
{
    float a = atan(d.z, d.x), fold = a / 6.2831853, e = d.y;
    vec3 sum = vec3(0.0);
    for (int i = 0; i < 3; ++i) {
        float k = float(i), foot = 0.16 + 0.13 * k + 0.075 * sin(a * (2.0 + k) + time * 0.06 + 2.0 * k) + 0.030 * sin(a * (7.0 + 2.0 * k) - time * 0.17) + 0.010 * sin(a * (19.0 + k) + time * 0.4);
        float up = e - foot;
        if (up <= -0.015) continue;
        float rays = lapnoise(vec2(fold * (220.0 + 60.0 * k) + sin(a * 9.0 + time * 0.1) * 3.0, time * 0.25 + 3.5 * k), 220.0 + 60.0 * k), tall = 0.09 + 0.38 * lapnoise(vec2(fold * 37.0 + time * 0.05, time * 0.08 + 5.0 * k), 37.0);
        float veil = smoothstep(-0.015, 0.012, up) * exp(-max(up, 0.0) / (tall * (0.45 + 0.8 * rays)));
        float t = shimmer(here.x, 0.0) + 0.17 * k + fold * 2.0;
        sum += mix(bow(t + 0.35), bow(t + 0.62), clamp(up / 0.35, 0.0, 1.0)) * veil * (0.35 + 0.85 * rays) * (0.62 + 0.38 * sin(a * 3.0 + k * 2.0 + time * 0.05)) * (0.7 + 0.8 * heard(0.2 + 0.3 * k));
    }
    return sum * (0.95 + 0.40 * treble + 0.14 * nitro);
}
/*v*/void MAIN()
{
    // The road turns and climbs, so the world turns around it.
    vec3 d = normalize(way), col;
    float soft = fwidth(d.y) + 1e-5, turned_ = atan(here.z), c = cos(turned_), s = sin(turned_);
    d = normalize(vec3(d.x * c - d.z * s, d.y + rise.y * d.x, d.z * c + d.x * s));
/*M*/    // The wet road shows the sky that is over it.
    d.y = abs(d.y);
/*m*/    float a = atan(d.z, d.x), fine_ = fwidth(d.y);
    if (d.y > -soft) {
        // What stands in front first: there is no sky to work out behind a tower.
        vec4 t = d.y < /*R*/0.16/*r*//*V*/0.11/*v*/ ? city(a, d.y, soft) : vec4(0.0), l = d.y < /*R*/0.19/*r*//*V*/0.31/*v*/ && t.a < 0.999 ? land(a, d.y, soft) : vec4(0.0);
        l.a = min(l.a, 1.0);
        col = vec3(0.0);
        if (t.a + l.a * (1.0 - t.a) < 0.999) {
        vec2 cover = clouds(d)/*V*/ * vec2(mix(0.40, 1.0, light), 1.0)/*v*/;
        col = clouded(d, cover);
        vec2 g = vec2(a * 60.0, d.y * 70.0), i = floor(g);
        float h = hash2(i), star = step(0.955, h) * smoothstep(0.10, 0.0, length(fract(g) - 0.5 - 0.6 * (vec2(fract(h * 91.0), fract(h * 57.0)) - 0.5)));
        if (star > 0.0 && light < 0.99) col += ink.rgb * star * (0.6 + 0.4 * sin(time * (1.0 + h) + h * 90.0)) * smoothstep(0.12, 0.4, d.y) * (1.0 - light) * (1.0 - 0.8 * cover.x);
/*V*/        // A clear winter night, so that the lights have it to themselves.
        col *= mix(0.55, 1.0, light);
/*v*/        vec3 veils = curtains(d);
        col = mix(col + veils, col * (0.775 + 0.5 * veils), light);
        }
        col = mix(mix(col, l.rgb, l.a), t.rgb, t.a);
        // The glow of the city in the haze.
        col += mix(gas(pick(1.0)), gas(pick(0.0)), 0.5 + 0.5 * sin(a * 2.0)) * exp(-max(d.y, 0.0) * 26.0) * mix(0.075, 0.02, light) * (1.0 + 1.2 * bass);
    }
/*S*/    if (d.y < soft) col = mix(water(vec3(d.x, min(d.y, -1e-4), d.z), CAMERA_POSITION, fine_), d.y > -soft ? col : vec3(0.0), smoothstep(-soft, soft, d.y));
/*s*/    FRAGCOLOR = vec4(col, 1.0);
}
