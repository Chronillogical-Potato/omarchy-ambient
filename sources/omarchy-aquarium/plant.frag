VARYING vec3 world;
VARYING vec4 leaf;

// Light through ripples: a net of bright lines.
float net(vec2 p)
{
    p = mod(p, 6.2832) - 250.0;
    vec2 i = p;
    float c = 1.0;
    for (int n = 0; n < 4; ++n) {
        float t = time * 0.6 * (1.0 - 3.5 / float(n + 1));
        i = p + vec2(cos(t - i.x) + sin(t + i.y), sin(t - i.y) + cos(t + i.x));
        c += 1.0 / length(vec2(p.x / (sin(i.x + t) / 0.005), p.y / (cos(i.y + t) / 0.005)));
    }
    return min(pow(abs(1.17 - pow(c / 4.0, 1.4)), 8.0), 1.5);
}
// What falls on a point that faces up this much, 0..1.
vec3 lamp(vec3 p, float up)
{
    vec3 tint = mix(mix(hueC.rgb, vec3(1.0), 0.80), vec3(1.0), light);
    float deep = clamp((p.y + 11.0) / 22.0, 0.0, 1.0);
    return tint * (mix(0.80, 1.25, deep) * mix(0.62, 1.0, up) + net(p.xz * 0.20 + p.y * 0.06) * up * mix(1.0, 0.32, light))
        * mix(1.55, 1.04, light) * (1.0 + (kick * 0.28 + bass * 0.18) * mix(1.0, 0.3, light));
}
// Open water in a direction.
vec3 open_(vec3 d)
{
    float up = clamp(d.y * 1.5 + 0.52, 0.0, 1.0);
    float sun = exp(-dot(d.xy - vec2(0.10, 0.30), d.xy - vec2(0.10, 0.30)) * 5.0);
    vec3 dark = mix(mix(sky.rgb, hueA.rgb, 0.22) * 0.92, mix(sky.rgb, hueC.rgb, 0.70), up * up) + mix(hueC.rgb, vec3(1.0), 0.25) * sun * 0.42;
    vec3 pale = mix(mix(sky.rgb, hueC.rgb, 0.46), mix(sky.rgb, hueC.rgb, 0.16), up) + sun * 0.05;
    return mix(dark, pale, light);
}
vec3 through(vec3 c, vec3 p)
{
    vec3 d = p - CAMERA_POSITION;
    float far = length(d);
    return mix(c, open_(d / far), 1.0 - exp(-max(far - 17.0, 0.0) * mix(0.015, 0.014, light)));
}

void MAIN()
{
    vec3 hue;
    if (kind == 0) hue = mix(hueE.rgb, hueC.rgb, 0.16 + 0.12 * leaf.z);
    else {
        // Some stands are red where the light reaches them, as they are in a good tank.
        vec3 red = mix(hueF.rgb, hueB.rgb, 0.30), lime = mix(hueE.rgb, hueD.rgb, 0.42);
        hue = mix(lime, mix(lime, red, smoothstep(0.15, 0.85, leaf.y)), step(0.45, leaf.z));
    }
    hue = mix(hue, mix(sky.rgb, ink.rgb, 0.3), 0.10);
    float vein = kind == 0 ? 0.88 + 0.12 * cos(leaf.x * 14.0) : 0.75 + 0.40 * leaf.w;
    vec3 col = hue * vein * (0.34 + 0.72 * leaf.y) * lamp(world, 0.25 + 0.6 * leaf.y);
    FRAGCOLOR = vec4(through(col, world), 1.0);
}
