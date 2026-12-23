VARYING vec3 world;
VARYING vec3 turned;
VARYING vec2 own;
VARYING vec3 lamps;
VARYING vec2 shine;

@common
void MAIN()
{
    vec3 look = CAMERA_POSITION - world, n = normalize(turned), tone = gas(mix(hueD.rgb, vec3(1.0, 0.60, 0.08), 0.5));
    float away = length(look);
    look /= away;
    // Cells in from the outline of the mark: a bright rim and a softer middle.
    float d = (0.5 - texture(outline, (own + 12.5) / 25.0).r) * 8.0, a = fwidth(d) + 1e-3, rim = smoothstep(0.42 + a, 0.42 - a, abs(d - 0.30));
    float glint = pow(max(dot(reflect(-look, n), normalize(vec3(-0.35, 0.75, 0.25))), 0.0), 18.0);
    vec3 c = lit(tone * mix(0.22, 0.60, light), n, lamps) + tone * mix(0.20, 0.16, light) * (1.0 + 0.5 * kick);
    c += mix(tone, vec3(1.0), 0.12) * rim * mix(0.55, 0.30, light) + vec3(1.0, 0.90, 0.65) * glint * 0.5;
    c *= 1.0 + 0.35 * shine.x;
    c = mix(c, heaven(vec3(-look.x, 0.05, -look.z)), smoothstep(110.0, 235.0, away));
    if (shine.y < 0.0) c *= 0.8;
    FRAGCOLOR = vec4(min(c, vec3(5.0)), 1.0);
}
