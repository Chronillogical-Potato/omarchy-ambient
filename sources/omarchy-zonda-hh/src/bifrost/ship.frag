VARYING vec3 world;
VARYING vec3 turned;
VARYING vec3 own;
VARYING vec2 spot;
VARYING vec3 lamps;

@common
@norse
void MAIN()
{
    vec3 look = CAMERA_POSITION - world, n = normalize(turned), glow = vec3(0.0);
    float away = length(look);
    look /= away;
    int kind = int(own.x + 0.5);
    vec3 dye = gas(pick(floor(own.z + 1.5))), aurora = bow(shimmer(here.x + world.x, 0.0) + 0.6), base;
    vec3 oak = mix(vec3(0.075, 0.042, 0.023), vec3(0.33, 0.22, 0.135), light);
    if (kind == 1) {
        // Wool in broad stripes, with the mark on it; the lights behind shine through.
        vec2 p = vec2(spot.x - 0.5, spot.y - 0.52) * vec2(9.2, 7.4);
        float e = fwidth(p.x) + 1e-3, stripe = smoothstep(-e, e, sin(spot.x * 6.2831853 * 4.0) * 0.36);
        vec3 wool = mix(mix(sky.rgb, ink.rgb, 0.70), vec3(0.80, 0.74, 0.62), 0.45);
        base = mix(wool * mix(0.42, 0.72, light), dye * mix(0.30, 0.50, light), stripe);
        vec2 q = p / 0.27;
        float mark = (0.5 - texture(outline, (vec2(CAMERA_POSITION.x > world.x ? -q.x : q.x, q.y) + 12.5) / 25.0).r) * 8.0, on = max(abs(q.x), abs(q.y)) < 12.0 ? smoothstep(-e * 4.0, e * 4.0, mark) : 0.0;
        base = mix(base, mix(sky.rgb * 0.25, ink.rgb * 0.2, light), on * 0.85);
        glow = mix(wool, dye, stripe) * (0.10 + 0.30 * heard(spot.y)) * mix(1.0, 0.2, light) + dye * on * (0.45 + 0.9 * bass);
        base *= 0.85 + 0.15 * smoothstep(0.0, 0.04, abs(fract(spot.y * 5.0) - 0.5));
    } else if (kind == 3) {
        float r = length(spot);
        base = mod(floor(own.y + 0.5), 2.0) < 0.5 ? dye * mix(0.26, 0.5, light) : mix(sky.rgb, ink.rgb, 0.7) * mix(0.3, 0.7, light);
        base = mix(base, vec3(0.20), step(r, 0.24));
    } else {
        // Strakes lapped over each other.
        float lap_ = kind == 0 ? fract(spot.y * 7.0) : 0.5;
        base = oak * mix(0.40, 1.15, smoothstep(0.0, 0.25, lap_));
        if (kind == 2) base = mix(base, mix(hueD.rgb, vec3(0.9, 0.62, 0.25), 0.5) * mix(0.20, 0.5, light), step(0.5, abs(own.y)) * 0.7);
        // Foam of light along the keel, where she cuts the air.
        if (kind == 0) glow = aurora * exp(-spot.y * 5.0) * (0.45 + 0.8 * mid);
    }
    FRAGCOLOR = vec4(seen_(base, n, look, away, lamps, aurora, 0.10, glow), 1.0);
}
