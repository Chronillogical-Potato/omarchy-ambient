void MAIN()
{
    vec2 d = 1.5 / INPUT_SIZE;
    vec3 col = textureLod(INPUT, INPUT_UV, 0.0).rgb * 0.25
        + (textureLod(INPUT, INPUT_UV + vec2(-d.x, -d.y), 0.0).rgb
         + textureLod(INPUT, INPUT_UV + vec2( d.x, -d.y), 0.0).rgb
         + textureLod(INPUT, INPUT_UV + vec2(-d.x,  d.y), 0.0).rgb
         + textureLod(INPUT, INPUT_UV + vec2( d.x,  d.y), 0.0).rgb) * 0.125
        + (textureLod(INPUT, INPUT_UV + vec2( 0.0, -d.y * 1.5), 0.0).rgb
         + textureLod(INPUT, INPUT_UV + vec2( 0.0,  d.y * 1.5), 0.0).rgb
         + textureLod(INPUT, INPUT_UV + vec2(-d.x * 1.5, 0.0), 0.0).rgb
         + textureLod(INPUT, INPUT_UV + vec2( d.x * 1.5, 0.0), 0.0).rgb) * 0.0625;
    FRAGCOLOR = vec4(col * (glowStrength * glowStrength), 1.0);
}
