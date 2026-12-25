VARYING vec3 world;
VARYING vec3 turned;
VARYING vec2 at;
VARYING vec3 lamps;

@common
// The track of the train, of concrete, with a line of light along it.
void MAIN()
{
    vec3 look = CAMERA_POSITION - world, n = normalize(turned);
    float away = length(look), along = here.x + at.x, deep = world.y - middle(at.x).y, a = fwidth(deep) + 1e-3;
    look /= away;
    if (dot(n, look) < 0.0) n = -n;
    vec3 base = mix(mix(sky.rgb, ink.rgb, 0.10) * 0.40 + 0.004, vec3(0.50, 0.52, 0.55), light * 0.8) * (1.0 - 0.5 * smoothstep(0.10, 0.04, abs(fract(along / 24.0) - 0.5) * 24.0) * smoothstep(0.5, 0.1, fwidth(along)));
    vec3 c = lit(base, n, lamps) + tint(along / GATE) * smoothstep(0.05 + a, 0.03, abs(deep - 4.85)) * (0.7 + 0.8 * wave(at.x)) * mix(1.0, 0.6, light);
    c = mix(c, heaven(vec3(-look.x, 0.03, -look.z)), smoothstep(110.0, 255.0, away));
    FRAGCOLOR = vec4(c, 1.0);
}
