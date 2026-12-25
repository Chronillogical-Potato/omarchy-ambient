VARYING vec3 world;
VARYING vec3 turned;
VARYING vec3 own;

@common
@norse
void MAIN()
{
    vec3 look = CAMERA_POSITION - world, n = normalize(turned);
    float away = length(look), feather = 0.75 + 0.25 * sin(own.z > 0.5 ? own.x * 70.0 : own.y * 30.0);
    look /= away;
    vec3 aurora = bow(shimmer(here.x + world.x, 0.0) + 0.5);
    vec3 base = mix(vec3(0.010, 0.011, 0.016), vec3(0.035, 0.037, 0.048), light) * feather;
    float eye = own.z < 0.5 ? smoothstep(0.05, 0.03, abs(own.y - 0.15)) * smoothstep(0.10, 0.06, abs(abs(fract(own.x) - 0.5) - 0.25)) : 0.0;
    FRAGCOLOR = vec4(seen_(base, n, look, away, neon(world, n) * 0.4, aurora * 0.06, 0.05, aurora * eye * 1.5), 1.0);
}
