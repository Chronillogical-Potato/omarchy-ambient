VARYING vec2 spot;
VARYING vec3 world;
VARYING vec3 turned;
VARYING vec3 trait;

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

SHARED_VARS { float reach; };
void DIRECTIONAL_LIGHT() { SHARED.reach = SHADOW_CONTRIB; }
void AMBIENT_LIGHT() {}
void SPECULAR_LIGHT() {}

// Three small leaves on each card.
float leafBox(vec2 p)
{
    return abs(p.x) - 0.62 * sqrt(max(p.y * (1.0 - p.y), 0.0)) * step(0.0, p.y);
}
void MAIN()
{
    SHARED.reach = 1.0;
    if (dot(spot, spot) > 1.002) discard;
    if (leafBox(spot) > -0.001) {
        // cos(2.1) = -0.5048461, sin(2.1) = 0.8632094; cos(4.2) = -0.4902608, sin(4.2) = -0.8715758
        vec2 p1 = vec2(-0.5048461 * spot.x - 0.8632094 * spot.y, 0.8632094 * spot.x - 0.5048461 * spot.y);
        if (leafBox(p1) > -0.001) {
            vec2 p2 = vec2(-0.4902608 * spot.x + 0.8715758 * spot.y, -0.8715758 * spot.x - 0.4902608 * spot.y);
            if (leafBox(p2) > -0.001) discard;
        }
    }
    BASE_COLOR = vec4(1.0);
}
void POST_PROCESS()
{
    float id = fract(trait.x);
    vec3 green = mix(mix(hueE.rgb, vec3(0.16, 0.40, 0.12), 0.62) * 0.55, hueD.rgb * 0.7, 0.05 + 0.14 * id);
    vec3 col = green * (sunshine() * (0.35 + 0.65 * abs(dot(normalize(turned), sun))) * SHARED.reach + shade(turned) * (0.65 + 0.35 * trait.y) + lanterns(world, turned)) * (0.6 + 0.6 * id);
    col = mix(vec3(dot(col, vec3(0.30, 0.59, 0.11))), col, hued);
    COLOR_SUM = vec4(col, 1.0);
}
