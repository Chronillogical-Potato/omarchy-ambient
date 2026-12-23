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

void MAIN()
{
    SHARED.reach = 1.0;
    // Five petals, notched at the tip: skip trig/pow in the empty outer corners and inner core.
    float r2 = dot(spot, spot);
    if (r2 > 0.9409) discard;
    if (r2 > 0.0256) {
        float r = sqrt(r2), f = abs(fract(atan(spot.y, spot.x) * (5.0 / 6.2832)) - 0.5) * 2.0;
        float edge = 0.97 * pow(max(1.0 - f * f, 0.0), 0.33) - 0.17 * smoothstep(0.30, 0.0, f);
        if (r > max(edge, 0.16)) discard;
    }
    BASE_COLOR = vec4(1.0);
}
void POST_PROCESS()
{
    float r = length(spot), a = atan(spot.y, spot.x), f = abs(fract(a * 5.0 / 6.2832) - 0.5) * 2.0, id = trait.x;
    vec3 white = mix(ink.rgb, vec3(1.0), mix(0.45, 0.9, light)), rose = mix(hueB.rgb, hueF.rgb, 0.45);
    vec3 base = mix(rose, mix(rose, white, 0.30 + 0.45 * fract(id * 5.3)), smoothstep(0.05, 0.55, r));
    base *= 0.82 + 0.18 * smoothstep(1.0, 0.7, f);
    if (r < 0.27 && fract(a * 1.9 + r * 9.0) < 0.42) base = mix(base, hueD.rgb, 0.8);
    vec3 n = normalize(turned), look = normalize(CAMERA_POSITION - world);
    // Thin enough for light to come through, whichever side it falls on.
    float through = 0.55 * abs(dot(n, sun)) + 0.45;
    vec3 col = base * (sunshine() * through * mix(0.30, 1.0, SHARED.reach) + shade(vec3(0.0, 1.0, 0.0)) * mix(0.95, 0.75, light) + lanterns(world, n));
    col += base * 0.40 * pow(max(dot(-look, sun), 0.0), 3.0) * SHARED.reach;
    col *= 0.74 + 0.40 * trait.z;
    col *= 1.0 + trait.y * trait.y * mix(1.2, 0.14, light);
    COLOR_SUM = vec4(col, 1.0);
}
