VARYING vec3 world;
VARYING vec3 turned;
VARYING vec3 own;
VARYING vec3 lamps;
VARYING float along;

@common
@haze
void MAIN()
{
    vec3 look = CAMERA_POSITION - world, n = normalize(cross(dFdx(world), dFdy(world)));
    float away = length(look), end = 50.0 - abs(own.x), a = fwidth(own.y) + 1e-3;
    look /= away;
    if (dot(n, look) < 0.0) n = -n;
    vec3 stripe = gas(hueA.rgb), base = mix(mix(sky.rgb, vec3(0.70, 0.74, 0.80), 0.55) * 0.55, vec3(0.86, 0.88, 0.91), light);
    base = mix(base, stripe * mix(0.45, 0.7, light), smoothstep(0.16 + a, 0.16, abs(own.y - 1.30)));
    vec3 r = reflect(-look, n), c = lit(base, n, lamps * 1.6) + heaven(vec3(r.x, abs(r.y), r.z)) * 0.18;
    // A row of windows in each car, and the glass of the cab.
    float w = abs(fract(own.x / 1.5) - 0.5), fade = smoothstep(0.2, 0.8, fwidth(own.x / 1.5)), pane = smoothstep(0.30 + a, 0.30, abs(own.y - 2.15)) * mix(smoothstep(0.40, 0.36, w), 0.75, fade) * smoothstep(9.0, 9.5, end) * step(0.6, abs(fract(own.x / 24.0 + 0.5) - 0.5) * 24.0);
    c = mix(c, mix(vec3(1.0, 0.88, 0.66), hueD.rgb, 0.25) * mix(1.15, 0.35, light), pane);
    float cab = smoothstep(3.6, 3.9, end) * smoothstep(6.6, 6.2, end) * smoothstep(0.75, 0.95, n.y + 0.55);
    c = mix(c, sky.rgb * 0.1 + heaven(vec3(r.x, abs(r.y), r.z)) * 0.25, cab);
    float lamp = smoothstep(0.55, 0.30, end) * smoothstep(1.4, 1.0, own.y);
    c += (own.x > 0.0 ? vec3(1.0, 0.95, 0.85) : gas(hueF.rgb)) * lamp * 2.0;
    c += stripe * smoothstep(0.05 + a, 0.03, abs(own.y - 0.42)) * 1.1;
    c = mix(c, heaven(vec3(-look.x, 0.05, -look.z)), smoothstep(110.0, 258.0, away));
    FRAGCOLOR = vec4(c, 1.0) * mist(along);
}
