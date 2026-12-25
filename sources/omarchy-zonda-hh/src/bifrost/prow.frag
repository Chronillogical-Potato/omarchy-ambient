VARYING vec3 world;
VARYING vec3 turned;
VARYING vec3 own;
VARYING vec3 lamps;

@common
@norse
void MAIN()
{
    vec3 look = CAMERA_POSITION - world, n = normalize(turned);
    float away = length(look), t = own.y, x = world.x, head = smoothstep(0.90, 0.925, t);
    look /= away;
    // Its two broad faces are carved, its edges are plain.
    float broad = smoothstep(0.45, 0.75, abs(n.x)), y = fract(own.x * 2.0) * 2.0 - 1.0;
    float cut = plait(vec2(t * 120.0, y * 1.15)) * broad * (1.0 - head);
    float grain = noise(vec2(t * 26.0, own.x * 60.0));
    vec3 oak = mix(mix(vec3(0.060, 0.032, 0.017), vec3(0.140, 0.080, 0.042), grain), mix(vec3(0.24, 0.155, 0.09), vec3(0.42, 0.29, 0.18), grain), light);
    oak = mix(oak, oak * (0.6 + 1.2 * sky.rgb) + sky.rgb * 0.05, 0.4) * mix(1.0, mix(0.45, 1.25, cut), broad);
    vec3 gold = mix(hueD.rgb, vec3(0.90, 0.62, 0.25), 0.45), aurora = bow(shimmer(here.x + x, 0.0) + 0.10 + t * 0.5);
    float near = 0.30 + 0.9 * exp(-abs(x) / 34.0) + 1.1 * wave(x), level = heard(t);
    // Gold on the rim of the carving; the light of the bridge climbs in its grooves.
    float climb_ = fract(t * 1.5 - time * 0.35 + own.z * 0.31), run = pow(climb_, 5.0) * smoothstep(1.0, 0.9, climb_);
    vec3 glow = aurora * (1.0 - cut) * broad * (1.0 - head) * (0.04 + 0.7 * run + 0.9 * level * level) * near;
    vec3 base = mix(oak, gold * mix(0.26, 0.55, light), smoothstep(0.82, 0.9, abs(y)) * broad * 0.85);
    // The head: scales of gold, and an eye that burns.
    float eye = smoothstep(0.034, 0.022, length(vec2((t - 0.945) * 9.0, (abs(fract(own.x * 2.0) - 0.5) - 0.06) * 0.7)));
    base = mix(base, gold * mix(0.22, 0.50, light) * (0.6 + 0.6 * noise(vec2(t * 260.0, own.x * 22.0))), head);
    glow += gas(mix(hueF.rgb, hueD.rgb, 0.3)) * eye * head * (1.2 + 1.5 * kick);
    FRAGCOLOR = vec4(seen_(base, n, look, away, lamps, aurora, 0.35 + 0.5 * head, glow), 1.0);
}
