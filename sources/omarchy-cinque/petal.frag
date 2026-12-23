VARYING vec2 spot;
VARYING vec4 tone;
VARYING vec3 world;

// The hour: a bright afternoon on light themes, the last of dusk on dark ones.
vec3 heaven(vec3 d)
{
    float up = clamp(d.y, 0.0, 1.0), near = pow(max(dot(normalize(vec3(d.x, 0.0, d.z)), normalize(vec3(sun.x, 0.0, sun.z))), 0.0), 2.0);
    vec3 rose = mix(hueB.rgb, hueD.rgb, 0.42);
    vec3 dusk = mix(sky.rgb * 0.75 + hueA.rgb * 0.16, sky.rgb * 0.75 + hueA.rgb * 0.05, sqrt(up));
    dusk = mix(dusk, rose * 0.72, exp(-up * 4.2) * (0.42 + 0.38 * near));
    vec3 day = mix(mix(sky.rgb, vec3(1.0, 0.95, 0.87), 0.55), mix(sky.rgb, mix(hueC.rgb, hueA.rgb, 0.4), 0.46), sqrt(up));
    return mix(dusk, day, light);
}
// The woods along the shore, seen from up here.
vec3 shore() { return mix(mix(sky.rgb * 0.55, mix(hueE.rgb, vec3(0.10, 0.22, 0.14), 0.6), 0.20) * 0.80, mix(mix(hueE.rgb, vec3(0.20, 0.36, 0.16), 0.55), hueA.rgb, 0.18) * 0.52, light); }
vec3 sunshine() { return mix(mix(mix(hueB.rgb, hueD.rgb, 0.55), vec3(1.0), 0.35) * 0.62, vec3(1.42, 1.22, 0.96), light); }
vec3 shade(vec3 n)
{
    vec3 night = mix(sky.rgb * 0.9 + hueA.rgb * 0.20 + ink.rgb * 0.10, sky.rgb * 0.5 + mix(hueB.rgb, hueD.rgb, 0.5) * 0.12, 0.5 - 0.5 * n.y);
    vec3 day = mix(vec3(0.42, 0.47, 0.57), vec3(0.37, 0.32, 0.27), 0.5 - 0.5 * n.y);
    return mix(night, day, light);
}
// The two lanterns and the gate they hang by.
vec3 flame() { return mix(hueD.rgb, vec3(1.0, 0.86, 0.62), 0.45); }
vec3 lanterns(vec3 p, vec3 n)
{
    vec3 sum = vec3(0.0);
    vec3 at[3] = vec3[3](vec3(-2.75, 2.0, -7.9), vec3(1.35, 2.0, -7.9), vec3(-0.7, 1.3, -7.6));
    for (int i = 0; i < 3; ++i) {
        vec3 way = at[i] - p;
        float d2 = dot(way, way);
        sum += flame() * (0.35 + 0.65 * max(dot(n, way / sqrt(d2 + 0.01)), 0.0)) * (i == 2 ? 1.5 : 1.0) / (0.5 + d2 * 0.62);
    }
    return sum * mix(1.35 + 0.8 * bass, 0.10, light);
}
vec3 lit(vec3 albedo, vec3 p, vec3 n, float reach) { return albedo * (sunshine() * max(dot(n, sun), 0.0) * reach + shade(n) + lanterns(p, n)); }

void MAIN()
{
    if (abs(spot.x) > 0.713 || spot.y < -1.0 || spot.y > 0.80 + abs(spot.x) * 0.75) discard;
    float wide = 0.66 * sqrt(max(0.0, 1.0 - spot.y * spot.y)) * (0.78 + 0.3 * spot.y);
    if (abs(spot.x) > wide) discard;
    vec3 white = mix(ink.rgb, vec3(1.0), 0.7), rose = mix(hueB.rgb, hueF.rgb, 0.45);
    vec3 base = mix(rose, white, 0.30 + 0.45 * tone.x);
    base = mix(base, rose, smoothstep(0.1, -0.9, spot.y) * 0.5);
    FRAGCOLOR = vec4(base * (sunshine() * 0.62 + shade(vec3(0.0, 1.0, 0.0)) + lanterns(world, vec3(0.0, 1.0, 0.0))) * mix(1.35, 1.0, light), 1.0);
}
