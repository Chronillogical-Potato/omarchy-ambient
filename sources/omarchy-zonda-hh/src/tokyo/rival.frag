VARYING vec3 world;
VARYING vec3 own;
VARYING vec4 which;
VARYING vec2 spot;
VARYING vec3 lamps;

@common
@street
void MAIN()
{
    vec3 look = CAMERA_POSITION - world, n = normalize(cross(dFdx(world), dFdy(world)));
    float away = length(look), kind = floor(which.w + 0.5), hue = floor(which.x + 0.5), side = abs(own.z), a = fwidth(own.y) + fwidth(own.z) + 1e-3, b = fwidth(own.x) + 1e-3;
    look /= away;
    // One that comes too close to the camera is not in its way.
    vec2 g = mod(floor(FRAGCOORD.xy), 4.0);
    if (away < 3.4 && away - 1.6 < 1.8 * (mod(g.x * 5.0 + g.y * 7.0 + 3.0 * mod(g.x + g.y, 2.0), 16.0) + 0.5) / 16.0) discard;
    if (dot(n, look) < 0.0) n = -n;
    bool under = world.y < middle(world.x).y;
    vec3 tube = gas(hue < 4.0 ? pick(hue) : hue < 5.0 ? hueE.rgb : hue < 6.0 ? hueD.rgb : mix(hueA.rgb, hueE.rgb, 0.5)), body_ = mix(mix(sky.rgb * 0.30 + 0.006, tube, 0.16), mix(vec3(0.90), tube, 0.72) * 0.62, light);
    // Two of them wear their color all over.
    if (mod(hue, 3.0) == 1.0) body_ = mix(tube * 0.34, tube * 0.70, light);
    if (kind == 1.0) {
        float ring = smoothstep(0.05 + a, 0.03, abs(spot.x - 0.72)), spoke = step(0.55, abs(sin(spot.y * 2.5))) * step(spot.x, 0.7) * step(0.2, spot.x);
        vec3 c = lit(vec3(0.02) + 0.10 * spoke, n, lamps) + tube * ring * (0.8 + 0.5 * which.z);
        FRAGCOLOR = vec4(mix(c, heaven(vec3(-look.x, 0.05, -look.z)), smoothstep(110.0, 258.0, away)), 1.0);
        return;
    }
    vec3 r = reflect(-look, n);
    float edge = pow(1.0 - max(dot(n, look), 0.0), 4.0);
    // The cabin: dark glass over the shoulders.
    float glass = kind == 0.0 ? smoothstep(0.0, 0.03 + a, own.y - (own.x > -0.1 ? 0.86 - 0.05 * own.x : 0.93)) * step(-1.5, own.x) * step(own.x, 1.1) * step(side, 0.92) : 0.0;
    body_ = mix(body_, sky.rgb * 0.06 + 0.002, glass);
    vec3 up = vec3(r.x, abs(r.y), r.z), c = lit(body_, n, lamps * 1.25) + (heaven(up) + (under ? vec3(0.0) : street(world, r, world.z - middle(world.x).x, 0.10))) * (0.08 + 0.10 * glass + 0.6 * edge);
    // Lines of light: along the sill, over the shoulders, across the tail and the nose.
    float sill = smoothstep(0.022 + a, 0.014, abs(own.y - 0.235)) * step(abs(own.x), 1.0) * step(0.9, side), crest = smoothstep(0.018 + a, 0.010, abs(own.y - (0.70 - 0.05 * own.x))) * step(own.x, 1.7) * step(-1.9, own.x) * step(0.80, side);
    c += tube * (sill * 1.6 + crest * 0.8) * (0.8 + 0.5 * kick);
    if (own.x < -1.98 && kind == 0.0) {
        // The tail: one bar the whole width, brighter on the brakes, and the flame below it.
        float bar = smoothstep(0.040 + a, 0.030, abs(own.y - 0.74)) * step(side, 0.90), split = step(0.03, abs(fract(own.z * 7.0) - 0.5) + smoothstep(0.02, 0.06, a));
        vec3 red = mix(vec3(1.0, 0.04, 0.03), gas(hueF.rgb), 0.25);
        c = mix(c, vec3(0.004), step(own.y, 0.80) * step(0.36, own.y) * 0.8);
        c += red * bar * split * (1.3 + 2.4 * which.y) + tube * smoothstep(0.02 + a, 0.012, abs(own.y - 0.50)) * step(side, 0.84) * 0.8;
        float jet = length(vec2(side - 0.30, own.y - 0.40));
        c += (mix(tube, vec3(1.0), 0.5) * smoothstep(0.10, 0.04, jet) + tube * exp(-jet * 9.0) * 0.8) * which.z * 2.6;
    }
    if (own.x > 1.95) c += vec3(1.0, 0.97, 0.92) * smoothstep(0.03 + a, 0.02, abs(own.y - 0.40)) * step(0.35, side) * 1.8;
    if (kind == 2.0) c += tube * step(own.x, -2.15) * 0.9;
    c = mix(c, heaven(vec3(-look.x, 0.05, -look.z)), smoothstep(120.0, 262.0, away));
    FRAGCOLOR = vec4(c * (under ? 0.85 : 1.0), 1.0);
}
