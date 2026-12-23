VARYING vec3 world;
VARYING vec3 face;
VARYING vec3 tilt;
VARYING float lift;

vec3 skyAt(vec3 d)
{
    float h = clamp(d.y, 0.0, 1.0);
    float sway = 0.5 + 0.5 * sin(d.x * 5.0 + time * 0.25);
    vec3 veil = mix(hueA.rgb, mix(hueC.rgb, hueB.rgb, sway), smoothstep(0.05, 0.4, h));
    return sky.rgb * mix(0.55, 0.9, light) + veil * exp(-abs(h - 0.16) * 8.0) * mix(0.46, 0.12, light);
}

void MAIN()
{
    vec3 toEye = normalize(CAMERA_POSITION - world);
    bool top = face.y > 0.5;
    // Each pillar is a flat mirror leaning with its wave.
    vec3 n = top ? normalize(vec3(tilt.x * 0.30, tilt.y, tilt.z * 0.30)) : normalize(face);
    vec3 r = reflect(-toEye, n);
    float fres = 0.22 + 0.78 * pow(1.0 - max(dot(n, toEye), 0.0), 3.0);

    vec3 body = mix(sky.rgb * 0.55 + hueA.rgb * 0.012, mix(sky.rgb, ink.rgb, 0.14), light);
    vec3 darkSea = body + skyAt(r) * fres * (top ? 1.0 : 0.18);
    vec3 lightSea = mix(body * 0.92, skyAt(r) * 0.95, fres * (top ? 0.55 : 0.12));
    vec3 col = mix(darkSea, lightSea, light);

    // The mark's own reflection: this ray against its plane.
    vec3 ro = (markInverse * vec4(world, 1.0)).xyz;
    vec3 rd = (markInverse * vec4(r, 0.0)).xyz;
    float s = -ro.z / (abs(rd.z) < 1e-4 ? 1e-4 : rd.z);
    if (s > 0.0) {
        vec2 q = (ro + rd * s).xy;
        // 25 cells across: the mark's 15 and 5 of glow around it.
        vec2 uv = q / 25.0 + 0.5;
        if (all(greaterThan(uv, vec2(0.0))) && all(lessThan(uv, vec2(1.0)))) {
            vec3 m = textureLod(mask, vec2(uv.x, uv.y), 1.0).rgb;
            float lit = mix(m.r, m.g, 0.55) * (1.0 / (1.0 + burst * 3.0));
            vec3 hue = mix(hueC.rgb, hueA.rgb, smoothstep(0.1, 0.6, uv.y));
            hue = mix(hue, hueB.rgb, smoothstep(0.55, 0.95, uv.y));
            float weight = (lit * 1.9 + m.b * m.b * 0.6) * (top ? 1.0 : 0.25);
            col += hue * weight * mix(0.95, 0.0, light);
            col = mix(col, hue * 0.8, clamp(weight * 0.6 * light, 0.0, 0.85));
        }
    }

    // Light pooled under the mark, and crests that catch it.
    float pool = exp(-dot(world.xz, world.xz) * 0.00006);
    col += hueA.rgb * pool * 0.16 * (1.0 + burst * 2.0) * (1.0 - light * 0.7);
    float crest = smoothstep(9.0, 34.0, lift);
    vec3 foam = mix(hueC.rgb, hueB.rgb, smoothstep(16.0, 44.0, lift));
    col += foam * crest * (top ? 1.6 : 0.8) * (1.0 - light);
    col = mix(col, foam, crest * 0.7 * light);
    if (!top) col *= mix(0.35, 1.0, smoothstep(-26.0, 0.0, world.y - lift));

    float far = smoothstep(420.0, 1150.0, distance(world, CAMERA_POSITION));
    vec3 haze = sky.rgb + hueA.rgb * 0.16 * (1.0 - light);
    FRAGCOLOR = vec4(mix(col, haze, far), 1.0);
}
