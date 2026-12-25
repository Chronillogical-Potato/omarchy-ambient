VARYING vec3 world;
VARYING vec3 turned;
VARYING vec3 own;
VARYING vec3 lamps;

@common
@norse
void MAIN()
{
    vec3 look = CAMERA_POSITION - world, n = normalize(turned);
    float away = length(look), x = world.x;
    look /= away;
    // Scales in rows, each set between two of the row before.
    vec2 p = vec2(own.x * 22.0, own.y * 1.55 - time * 0.8);
    float soft = fwidth(p.x) + fwidth(p.y), row = floor(p.y);
    vec2 g = vec2(fract(p.x + 0.5 * mod(row, 2.0)) - 0.5, fract(p.y));
    float edge = length(vec2(g.x * 1.25, g.y - 0.15)), scale = mix(smoothstep(0.78, 0.45, edge), 0.6, smoothstep(0.4, 1.0, soft));
    float own_ = mix(hash2(vec2(floor(p.x + 0.5 * mod(row, 2.0)), row)), 0.5, smoothstep(0.4, 1.0, soft));
    vec3 aurora = bow(shimmer(here.x + x, 0.0) + own.y * 0.006 + 0.25 * max(dot(n, look), 0.0) + 0.25);
    vec3 hide = mix(mix(sky.rgb * 0.35 + 0.008, hueE.rgb * 0.10, 0.5), mix(vec3(0.20, 0.27, 0.27), hueE.rgb * 0.5, 0.4), light);
    vec3 base = hide * (0.45 + 0.9 * scale) * (0.75 + 0.5 * own_);
    n = normalize(n + vec3(0.0, 0.35, 0.0) * (0.5 - g.y) * (1.0 - smoothstep(0.3, 0.8, soft)));
    // The music goes through him as light between the scales.
    float level = heard(fract(own.y / 40.0 - time * 0.12)), near = 0.35 + 0.9 * exp(-abs(x) / 70.0) + 1.0 * wave(x);
    vec3 glow = aurora * (1.0 - scale) * (0.10 + 1.1 * level * level) * near;
    float eye = own.z * smoothstep(0.050, 0.035, length(vec2(abs(own.x - 0.25) - 0.13, (own.y / 150.0 - 0.952) * 6.0)));
    glow += gas(mix(hueD.rgb, hueF.rgb, 0.35)) * eye * (1.8 + 1.5 * kick);
    FRAGCOLOR = vec4(seen_(base, n, look, away, lamps, aurora, 0.5 * scale, glow), 1.0);
}
