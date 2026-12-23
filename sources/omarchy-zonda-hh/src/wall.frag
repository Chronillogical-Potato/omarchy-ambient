VARYING vec3 world;
VARYING vec3 turned;
VARYING vec2 at;
VARYING vec3 lamps;

@common
void MAIN()
{
    vec3 look = CAMERA_POSITION - world, n = normalize(turned);
    float away = length(look), along = here.x + at.x, deep = world.y - middle(at.x).y, tall = abs(deep), side = abs(at.y);
    look /= away;
    if (dot(n, look) < 0.0) n = -n;
    vec3 base = mix(mix(sky.rgb, ink.rgb, 0.10) * 0.40 + 0.004, mix(sky.rgb, vec3(0.10, 0.11, 0.14), 0.86) * 0.80, light), tube = tint(along / GATE);
    // Slabs with a joint every four meters.
    float joint = smoothstep(0.06, 0.0, abs(fract(along / 4.0) - 0.5) * 4.0 - 0.0) * smoothstep(0.5, 0.05, fwidth(along));
    base *= 1.0 - 0.6 * joint;
    vec3 col = lit(base, n, lamps);
    vec3 r = reflect(-look, n);
    col += heaven(vec3(r.x, abs(r.y), r.z)) * 0.30 * pow(1.0 - max(dot(n, look), 0.0), 4.0);
    // Two strips of light: one steady, one that shows the music running away from the car.
    float near = min(2.4, 0.42 + 0.9 * exp(-at.x * at.x / 420.0) + 1.2 * wave(at.x) + 0.45 * nitro), a = fwidth(tall) + 1e-4;
    float top = 1.0 - smoothstep(0.030, 0.030 + a * 1.5, abs(tall - 0.80)), low_ = 1.0 - smoothstep(0.060, 0.060 + a * 1.5, abs(tall - 0.42));
    float cell = smoothstep(0.50, 0.40, abs(fract(along * 0.5) - 0.5)), level = heard(clamp(abs(at.x) / 60.0, 0.0, 1.0));
    // Below the road the wall stands for its own reflection.
    float inner = max(step(side, 7.32), step(deep, -0.01) * 0.6);
    col += tube * (top * 1.5 + exp(-abs(tall - 0.80) * 14.0) * 0.20) * near * inner * mix(1.0, 0.62, light);
    col += gas(mix(tube, hueB.rgb, 0.4)) * low_ * mix(cell, 0.8, smoothstep(0.3, 1.0, fwidth(along))) * (0.10 + 1.4 * level + 1.4 * wave(at.x)) * inner * mix(1.0, 0.7, light);
    // Arrows on the outside of a bend, that light up as the car leans into it.
    float turn_ = curve * sign(-at.y), v = fract((along + abs(tall - 0.60) * 1.6) / 2.4 - time * 1.6);
    col += gas(hueD.rgb) * smoothstep(0.55, 0.62, v) * smoothstep(1.0, 0.93, v) * step(abs(tall - 0.60), 0.13) * smoothstep(0.0030, 0.0075, turn_) * inner * smoothstep(60.0, 10.0, abs(at.x)) * mix(1.2, 0.8, light);
    col = mix(col, heaven(vec3(-look.x, 0.03, -look.z)), smoothstep(110.0, 255.0, away));
    FRAGCOLOR = vec4(col, 1.0);
}
