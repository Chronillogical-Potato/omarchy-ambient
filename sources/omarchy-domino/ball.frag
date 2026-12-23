VARYING vec3 world;
VARYING vec3 turned;

// The dark (or bright) room around the table.
vec3 room(vec3 d)
{
    float up = clamp(d.y * 1.4 + 0.25, 0.0, 1.0);
    vec3 dark = mix(sky.rgb * 0.55 + hueA.rgb * 0.045, sky.rgb * 0.9 + hueB.rgb * 0.05, up);
    vec3 pale = mix(mix(sky.rgb, hueA.rgb, 0.10), sky.rgb, up);
    return mix(dark, pale, light);
}
// What a polished face mirrors: two long lamps over the table.
vec3 lamps(vec3 r)
{
    vec2 q = r.xz / max(r.y, 0.05);
    float a = smoothstep(0.42, 0.20, abs(q.x + 0.55)) * smoothstep(1.7, 1.0, abs(q.y)), b = smoothstep(0.30, 0.12, abs(q.x - 0.95)) * smoothstep(1.4, 0.8, abs(q.y + 0.2));
    return (mix(hueC.rgb, vec3(1.0), 0.65) * a + mix(hueB.rgb, vec3(1.0), 0.55) * b * 0.8) * step(0.0, r.y);
}
// The color of a place on the mark.
vec3 paint(vec2 p)
{
    float t = clamp((p.x + p.y) / 280.0 + 0.5, 0.0, 1.0);
    vec3 c = mix(hueA.rgb, hueB.rgb, smoothstep(0.10, 0.62, t));
    return mix(c, hueC.rgb, smoothstep(0.62, 1.0, t));
}

void MAIN()
{
    vec3 n = normalize(turned), toEye = normalize(CAMERA_POSITION - world), r = reflect(-toEye, n);
    float edge = pow(1.0 - max(dot(n, toEye), 0.0), 3.0);
    vec3 col = mix(room(r) * 1.6, hueD.rgb, 0.55) * (0.45 + 0.6 * max(dot(n, normalize(vec3(-0.45, 0.80, 0.42))), 0.0));
    col += lamps(r) * 1.1 + hueD.rgb * edge * 0.7;
    FRAGCOLOR = vec4(col, 1.0);
}
