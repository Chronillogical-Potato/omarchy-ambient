VARYING vec2 spot;
VARYING vec4 tone;
void MAIN()
{
    vec3 line = mix(sky.rgb * 0.25, mix(ink.rgb, hueA.rgb, 0.35), light), col;
    if (tone.x > 0.5) {
        float r = length(spot);
        if (r > 1.0) discard;
        col = mix(mix(ink.rgb, sky.rgb, 0.06), mix(sky.rgb, vec3(1.0), 0.75), light);
        col = mix(col, line, smoothstep(0.72, 0.80, r) * light);
    } else {
        // A cherry petal: an oval with a notch at its tip.
        float w = 0.62 * sqrt(max(0.0, 1.0 - spot.y * spot.y)) * (0.75 + 0.3 * spot.y);
        if (abs(spot.x) > w || spot.y > 0.80 + abs(spot.x) * 0.75) discard;
        vec3 pink = mix(hueB.rgb, mix(ink.rgb, vec3(1.0), light), 0.30 + 0.35 * tone.y);
        col = mix(pink, mix(hueB.rgb, hueE.rgb, 0.4), smoothstep(0.1, -0.9, spot.y) * 0.7);
        col *= tone.z > 0.0 ? 1.0 : 0.80;
    }
    FRAGCOLOR = vec4(col, 1.0);
}
