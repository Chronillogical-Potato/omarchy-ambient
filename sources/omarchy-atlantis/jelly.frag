VARYING vec3 world;
VARYING vec3 turned;
VARYING vec4 bell;

// Shared by every shader of this scene. The sea along a look, brightest above
// and behind the temple.
vec3 sea(vec3 d)
{
    float up = smoothstep(-0.35, 0.85, d.y);
    vec3 dark = mix(mix(sky.rgb, hueA.rgb, 0.10) * 0.55, mix(sky.rgb, hueC.rgb, 0.50), up * up);
    dark += mix(hueC.rgb, hueA.rgb, 0.35) * exp(-dot(d.xy - vec2(0.0, 0.16), (d.xy - vec2(0.0, 0.16)) * vec2(2.2, 5.0))) * 0.30 * step(d.z, 0.0);
    vec3 pale = mix(mix(sky.rgb, hueC.rgb, 0.52), mix(sky.rgb, hueC.rgb, 0.12), smoothstep(-0.3, 0.7, d.y));
    return mix(dark, pale, light);
}
vec3 sink(vec3 c, vec3 p)
{
    vec3 v = p - CAMERA_POSITION;
    float far = length(v);
    return mix(c, sea(v / far), 1.0 - exp(-far * far * mix(0.000050, 0.000040, light)));
}
float net(vec2 p)
{
    p = mod(p, 6.2832) - 250.0;
    vec2 i = p;
    float c = 1.0;
    for (int n = 0; n < 4; ++n) {
        float t = time * 0.55 * (1.0 - 3.5 / float(n + 1));
        i = p + vec2(cos(t - i.x) + sin(t + i.y), sin(t - i.y) + cos(t + i.x));
        c += 1.0 / length(vec2(p.x / (sin(i.x + t) / 0.005), p.y / (cos(i.y + t) / 0.005)));
    }
    return min(pow(abs(1.17 - pow(c / 4.0, 1.4)), 8.0), 1.6);
}
// Everything that lights a point: the day far above, the relic between the
// columns, the lantern that follows the hand, and the ring a click sends out.
vec3 day(vec3 p, vec3 n)
{
    return mix(mix(hueC.rgb, vec3(1.0), 0.45), vec3(1.0), light) * (0.34 + 0.46 * max(n.y * 0.8 + n.z * 0.2 - n.x * 0.35, 0.0)
        + net(p.xz * 0.075 + p.y * vec2(0.05, 0.03)) * (0.15 + max(n.y, 0.0)) * 0.55) * mix(0.95, 1.12, light);
}
vec3 relic(vec3 p, vec3 n)
{
    vec3 to = vec3(0.0, 21.0, -13.0) - p;
    float d2 = dot(to, to);
    return mix(hueA.rgb, hueC.rgb, 0.25) * max(dot(n, to / sqrt(d2)) * 0.75 + 0.25, 0.0) / (1.0 + d2 * 0.0022) * beat * mix(1.15, 0.22, light);
}
vec3 lantern(vec3 p, vec3 n)
{
    vec3 to = lamp - p;
    float d2 = dot(to, to);
    return mix(hueD.rgb, vec3(1.0), 0.25) * max(dot(n, to / sqrt(d2)) * 0.8 + 0.2, 0.0) / (1.0 + d2 * 0.010) * mix(3.4, 0.8, light);
}
vec3 pulse(vec3 p)
{
    if (age > 20.0) return vec3(0.0);
    float r = distance(p, from) - age * 46.0;
    if (r > 18.0 || r < -140.0) return vec3(0.0);
    return mix(hueC.rgb, hueA.rgb, 0.4) * (exp(-r * r * 0.03) + 0.25 * exp(min(r, 0.0) * 0.08) * step(r, 0.0)) * exp(-age * 0.6) * mix(1.0, 0.5, light);
}

void MAIN()
{
    vec3 n = normalize(turned), toEye = normalize(CAMERA_POSITION - world);
    float edge = 1.0 - abs(dot(n, toEye)), ribs = pow(abs(cos(bell.x * 8.0)), 6.0);
    vec3 hue = mix(hueB.rgb, hueC.rgb, fract(bell.z * 0.38));
    float a = bell.y > 0.0 ? 0.10 + 0.55 * edge * edge + 0.16 * ribs : 0.20 * smoothstep(-1.0, 0.0, bell.y) + 0.10 * ribs;
    a += 0.3 * smoothstep(0.10, 0.0, abs(bell.y));
    vec3 col = hue * (0.9 + bell.w * 1.2) + pulse(world);
    float far = distance(world, CAMERA_POSITION);
    a = clamp(a * exp(-far * far * 0.00004), 0.0, 0.9);
    // Adds its light to dark water, covers bright water.
    FRAGCOLOR = vec4(mix(col, hue * 0.9, light) * a, a * light);
}
