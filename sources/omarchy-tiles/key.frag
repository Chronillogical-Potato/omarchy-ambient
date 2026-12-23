VARYING vec3 world;
VARYING vec3 face;
VARYING vec2 at;
VARYING float front;
void MAIN()
{
    vec3 n = normalize(face);
    vec3 toEye = normalize(CAMERA_POSITION - world);
    float lit = 0.45 + 0.55 * max(dot(n, normalize(vec3(0.2, 0.7, 0.7))), 0.0);
    vec3 hue = mix(hueA.rgb, hueB.rgb, at.x * 0.6);
    vec3 cap = mix(sky.rgb, ink.rgb, mix(0.14, 0.05, light)) * lit;
    vec3 col = cap + hue * (0.12 + down * 0.9) * (front > 0.5 ? 0.35 : 1.0);
    if (front > 0.5) {
        vec2 d = min(at, 1.0 - at) * span;
        float edge = 1.0 - smoothstep(0.8, 2.2, min(d.x, d.y));
        col += hue * edge * (0.7 + down * 1.6) * mix(1.0, 0.4, light);
        float text = texture(label, vec2(at.x, 1.0 - at.y)).r;
        col = mix(col, mix(ink.rgb * 1.15 + hue * down, ink.rgb, light), text);
    }
    FRAGCOLOR = vec4(col, 1.0);
}
