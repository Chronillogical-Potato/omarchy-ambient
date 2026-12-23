VARYING vec3 world;
VARYING vec3 face;
VARYING vec2 at;
VARYING float front;
void MAIN()
{
    vec3 n = normalize(face);
    vec3 toEye = normalize(CAMERA_POSITION - world);
    float rim = pow(1.0 - max(dot(n, toEye), 0.0), 3.0);
    vec3 rainbow = mix(hueA.rgb, hueB.rgb, 0.5 + 0.5 * sin(at.x * 3.0 + at.y * 2.0 - time * 1.8));
    vec3 trim = mix(own.rgb * 0.45, rainbow * 1.7, heat);
    trim = mix(trim, mix(own.rgb * 0.8, rainbow * 0.9, heat), light);
    vec3 col = trim;
    if (front > 0.5) {
        // Items are drawn top row first, in sRGB.
        vec3 shot = pow(texture(screen, vec2(at.x, 1.0 - at.y)).rgb, vec3(2.2));
        shot += shot * shot * 0.5 * (1.0 - light);
        vec2 d = min(at, 1.0 - at) * span;
        float line = 1.0 - smoothstep(1.3, 1.9, min(d.x, d.y));
        // A sheet of glass: one slow highlight across all the windows.
        vec3 r = reflect(-toEye, n);
        float sheen = smoothstep(0.90, 1.0, sin(r.x * 4.0 + r.y * 3.0 + time * 0.35)) * 0.10 + rim * 0.25;
        col = mix(shot + rainbow * sheen, trim, line);
    }
    FRAGCOLOR = vec4(col, shown);
}
