VARYING vec3 world;
VARYING vec3 turned;
VARYING vec3 own;
VARYING vec3 lamps;

@common
@norse
// Smooth metal, dark by night and white by day, with a line of light on the edge that
// looks at the road and the notes climbing in it.
void MAIN()
{
    vec3 look = CAMERA_POSITION - world, n = normalize(turned);
    float away = length(look), t = own.y, x = world.x, round_ = abs(fract(own.x + 0.5) - 0.5), a = fwidth(round_) + 1e-4;
    look /= away;
    vec3 base = mix(sky.rgb * 0.30 + ink.rgb * 0.012, mix(vec3(0.60, 0.63, 0.68), sky.rgb, 0.25), light);
    vec3 aurora = bow(shimmer(here.x + x, 0.0) + 0.10 + t * 0.45);
    // uv 0.5 of the way around is the edge toward the road.
    float edge = abs(round_ - 0.5), line_ = smoothstep(0.030 + a, 0.026, edge), halo = exp(-edge * 16.0);
    float near = 0.45 + 0.8 * exp(-abs(x) / 50.0) + 1.0 * wave(x), climb_ = fract(t * 1.2 - time * 0.30 + own.z * 0.31), run = pow(climb_, 6.0) * smoothstep(1.0, 0.94, climb_);
    vec3 glow = aurora * (line_ * (0.55 + 0.9 * heard(t) + 1.2 * run) + halo * 0.16 * (0.5 + run)) * near;
    FRAGCOLOR = vec4(seen_(base, n, look, away, lamps, aurora * 0.6, 0.75, glow), 1.0);
}
