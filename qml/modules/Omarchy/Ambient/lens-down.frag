vec3 tap(vec2 uv, float s, float lo)
{
    vec3 c = textureLod(INPUT, uv, 0.0).rgb * s;
    float lum = max(c.r, max(c.g, c.b));
    return min(c * smoothstep(lo, lo + 2.0, lum), vec3(12.0));
}

void MAIN()
{
    vec2 d = 1.0 / INPUT_SIZE;
    float s = glowStrength, lo = glowMin;
    vec3 col = tap(INPUT_UV, s, lo) * 0.25
        + (tap(INPUT_UV + vec2(-1.0, -1.0) * d, s, lo)
         + tap(INPUT_UV + vec2( 1.0, -1.0) * d, s, lo)
         + tap(INPUT_UV + vec2(-1.0,  1.0) * d, s, lo)
         + tap(INPUT_UV + vec2( 1.0,  1.0) * d, s, lo)) * 0.125
        + (tap(INPUT_UV + vec2(-2.0,  0.0) * d, s, lo)
         + tap(INPUT_UV + vec2( 2.0,  0.0) * d, s, lo)
         + tap(INPUT_UV + vec2( 0.0, -2.0) * d, s, lo)
         + tap(INPUT_UV + vec2( 0.0,  2.0) * d, s, lo)) * 0.0625;
    FRAGCOLOR = vec4(col * (s * s * s), 1.0);
}
