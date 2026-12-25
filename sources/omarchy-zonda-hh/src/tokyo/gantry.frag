VARYING vec3 world;
VARYING vec3 turned;
VARYING vec3 own;
VARYING vec3 which;
VARYING vec3 lamps;
VARYING float along;

@common
@haze
void MAIN()
{
    vec3 look = CAMERA_POSITION - world, n = normalize(turned);
    float away = length(look);
    look /= away;
    vec3 c = lit(mix(sky.rgb * 0.35 + 0.01, vec3(0.45, 0.47, 0.50), mix(0.10, 0.8, light)), n, lamps * 1.2);
    if (which.x > 0.5 && own.z < -0.5) {
        // Green, as they are over there, whatever the theme makes of green.
        float k = floor(which.y + 0.5);
        vec2 m = own.xy * vec2(6.2, 3.1), d = min(m, vec2(6.2, 3.1) - m);
        float a = fwidth(m.x) + fwidth(m.y) + 1e-3, rim = smoothstep(0.035 + a, 0.030, abs(min(d.x, d.y) - 0.12)), text = texture(exits, vec2((mod(k, 2.0) + own.x) / 2.0, 1.0 - (floor(k / 2.0) + 1.0 - own.y) / 2.0)).r;
        vec3 green = mix(hueE.rgb, vec3(0.02, 0.36, 0.16), 0.70);
        c = mix(green * mix(0.62, 0.85, light), vec3(0.95, 1.0, 0.97) * mix(0.95, 1.0, light), max(rim, text));
    }
    c = mix(c, heaven(vec3(-look.x, 0.05, -look.z)), smoothstep(130.0, 262.0, away));
    FRAGCOLOR = vec4(c, 1.0) * mist(along);
}
