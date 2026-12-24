VARYING vec2 spot;
VARYING vec3 sparkCol;
VARYING float sparkLight;
VARYING float sparkCrest;

void MAIN()
{
    float r2 = dot(spot, spot);
    if (r2 > 1.0) discard;
    float glow = exp(-r2 * 5.2);
    vec3 col = mix(sparkCol, vec3(1.0), glow * 0.55 * (1.0 - sparkLight));
    float alpha = glow * mix(0.75, 0.48, sparkLight) * (0.7 + 0.5 * bass + sparkCrest);
    FRAGCOLOR = vec4(col * alpha, alpha);
}
