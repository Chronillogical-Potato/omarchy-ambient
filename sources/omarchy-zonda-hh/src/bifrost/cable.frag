VARYING vec3 at;
VARYING vec2 lit_;

@common
void MAIN()
{
    // Plucked by the music: each has its own note, that runs up it.
    float note = heard(fract(at.z * 0.381966)), run = fract(at.x * 0.8 - time * 0.45 + at.z * 0.27), pulse = pow(run, 8.0) * smoothstep(1.0, 0.95, run);
    vec3 c = mix(bow(shimmer(here.x + lit_.y, 0.0) + 0.10 + 0.40 * at.x), vec3(1.0), 0.18);
    c *= (1.0 - at.y * at.y) * lit_.x * (0.34 + 0.8 * note * note + 0.9 * pulse + 0.8 * wave(lit_.y) + 0.2 * nitro);
    FRAGCOLOR = vec4(c * mix(1.0, 0.7, light), light * clamp(max(c.r, max(c.g, c.b)) * 1.2, 0.0, 0.85));
}
