VARYING vec3 world;
VARYING vec3 turned;
VARYING vec2 spot;
VARYING vec2 kind;
VARYING vec3 own;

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
    vec3 n = normalize(turned), look = normalize(CAMERA_POSITION - world);
    if (dot(n, look) < 0.0) n = -n;
    vec3 r = reflect(-look, n);
    float face = max(dot(n, look), 0.0), mirror = 0.06 + 0.70 * pow(1.0 - face, 5.0);
    vec3 c = heaven(vec3(r.x, max(r.y, 0.0), r.z));
    float hot = pow(max(dot(r, sun), 0.0), 700.0) * 3.0;
    c = mix(c, vec3(dot(c, vec3(0.30, 0.59, 0.11))), 0.45);
    mirror *= mix(0.9, 0.55, light);
    vec3 col = c * mirror * mix(1.5, 0.8, light) + sunshine() * hot + mix(vec3(0.012, 0.030, 0.036), vec3(0.006, 0.020, 0.027), light);
    // The black strip along the top, with the maker's name in it, and the sticker.
    float strip = smoothstep(0.835, 0.845, spot.x);
    vec2 b = vec2((spot.y - 0.5) / 0.52 + 0.5, (spot.x - 0.855) / 0.120);
    float word = all(greaterThan(b, vec2(0.0))) && all(lessThan(b, vec2(1.0))) ? texture(marks, vec2(1.0 - b.x, 0.5 * (1.0 - b.y))).a : 0.0;
    col = mix(col, vec3(0.012) + c * mirror * 0.9, strip);
    col = mix(col, vec3(0.80) * (sunshine() * 0.4 + shade(n)), word * strip);
    vec2 t = vec2(spot.y - 0.905, spot.x - 0.800);
    float tab = step(abs(t.x), 0.022) * step(abs(t.y), 0.018);
    col = mix(col, vec3(0.80, 0.85, 0.12) * (sunshine() * 0.4 + shade(n)), tab);
    FRAGCOLOR = vec4(col, clamp(mirror * 0.8 + mix(0.40, 0.90, light) + hot + strip + tab, 0.0, 1.0));
}
