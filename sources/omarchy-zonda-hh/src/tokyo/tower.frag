VARYING vec4 at;

@common
void MAIN()
{
    // Warm light from below, white where it was painted white, and the music climbs it.
    vec3 orange = mix(gas(mix(hueF.rgb, hueD.rgb, 0.45)), vec3(1.0, 0.30, 0.05), 0.55), c = mix(orange, vec3(1.0, 0.86, 0.70), step(0.5, fract(at.y * 5.5 + 0.2)) * 0.45);
    float deck = step(4.0, at.w), up = at.y * 1.1;
    c *= at.z * (0.50 + 0.35 * exp(-at.y * 3.0) + 0.9 * step(up, bass) * 0.5 + 0.5 * kick) * (1.0 - 0.4 * at.x * at.x);
    c = mix(c, vec3(1.0, 0.92, 0.80) * at.z * 0.9, deck);
    FRAGCOLOR = vec4(c * mix(1.0, 0.75, light), at.z * mix(deck * 0.8, 0.85, light));
}
