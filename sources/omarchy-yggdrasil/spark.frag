VARYING vec2 spot;
VARYING vec2 trait;
void MAIN()
{
    float m = max(1.0 - length(spot), 0.0);
    vec3 hue = trait.x < 0.4 ? hueG.rgb : trait.x < 0.75 ? hueY.rgb : hueC.rgb;
    FRAGCOLOR = vec4(hue * 1.6, m * m * trait.y * shown * (1.0 - 0.3 * light) * (0.7 + 0.8 * energy));
}
