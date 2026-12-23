VARYING vec3 world;
VARYING vec3 face;
VARYING vec2 stroke;
VARYING vec2 cell;
void MAIN()
{
    vec3 n = normalize(face);
    vec3 toEye = normalize(CAMERA_POSITION - world);
    float facing = max(dot(n, toEye), 0.0);
    float along = (cell.y + 7.5) / 15.0;
    vec3 hue = mix(mix(hueC.rgb, hueA.rgb, smoothstep(0.05, 0.6, along)), hueB.rgb, smoothstep(0.6, 1.0, along));
    float bevel = 1.0 - smoothstep(0.0, 0.3, abs(stroke.y - 0.5));
    float run = exp(-fract(stroke.x - time * 0.250032416) * 7.0);
    vec3 r = reflect(-toEye, n);
    vec3 col = hue * (0.22 + 0.3 * facing) + mix(hueC.rgb, hueB.rgb, r.y * 0.5 + 0.5) * pow(1.0 - facing, 2.5) * 0.7;
    col += hue * (bevel * 1.3 + run * 1.6 + pulse * 0.9);
    FRAGCOLOR = vec4(mix(col, hue * (0.6 + 0.4 * facing), light), 1.0);
}
