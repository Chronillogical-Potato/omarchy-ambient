VARYING vec2 spot;
VARYING vec4 trait;
void MAIN()
{
    // The mark fills 15 of the 25 cells of its picture.
    vec4 m = texture(mask, vec2(spot.x, -spot.y) * 0.31 + 0.5);
    if (m.r < 0.4) discard;
    float r = fract(trait.x * 5.37);
    vec3 hue = r < 0.40 ? hueM.rgb : r < 0.70 ? hueL.rgb : r < 0.9 ? hueC.rgb : hueY.rgb;
    vec3 col = mix(hue, ink.rgb, 0.12) * trait.y * 1.05;
    float air = (1.0 - exp(-max(trait.w - reach * 0.85, 0.0) * 0.022)) * 0.7;
    col *= 1.0 - air;
    col = mix(col, mix(hue, sky.rgb, air * 0.6), light);
    FRAGCOLOR = vec4(col, 1.0);
}
