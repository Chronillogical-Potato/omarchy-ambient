VARYING vec2 spot;
VARYING vec4 tone;

void MAIN()
{
    float r = length(spot), a;
    if (r > 1.0) discard;
    vec3 warm = mix(hueD.rgb, vec3(1.0), 0.35), col;
    if (tone.x > 1.5) {
        float halo = pow(1.0 - r, 2.6) * 0.55, core = smoothstep(0.085, 0.06, r), ring = smoothstep(0.02, 0.0, abs(r - 0.10)) * 0.6;
        a = clamp(halo * mix(1.0, 0.55, light) + core + ring, 0.0, 1.0);
        FRAGCOLOR = vec4(warm * (halo * mix(0.9, 0.6, light) + core * 1.5 + ring), a * light * 0.8);
    } else {
        if (tone.x > 0.5) a = 0.10 + 0.75 * smoothstep(0.62, 0.95, r) * smoothstep(1.0, 0.95, r) + 0.9 * smoothstep(0.24, 0.12, distance(spot, vec2(-0.38, 0.42)));
        else a = (1.0 - r) * (0.40 + 1.6 * tone.z + 2.2 * tone.y);
        col = mix(mix(hueC.rgb, vec3(1.0), 0.5), warm, tone.y);
        col = mix(col, tone.x > 0.5 ? vec3(1.0) : hueC.rgb * 0.7, light);
        a = clamp(a * tone.w, 0.0, 1.0);
        FRAGCOLOR = vec4(col * (1.0 + tone.z) * a, a * light);
    }
}
