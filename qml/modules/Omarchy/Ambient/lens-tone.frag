vec3 linearToSrgb(vec3 c)
{
    const vec3 a = vec3(0.055);
    return mix((vec3(1.0) + a) * pow(c, vec3(1.0 / 2.4)) - a, 12.92 * c, lessThan(c, vec3(0.0031308)));
}

void MAIN()
{
    vec4 src = textureLod(INPUT, INPUT_UV, 0.0);
    vec3 dither = (fract(vec3(dot(vec2(171.0, 231.0), gl_FragCoord.xy)) / vec3(103.0, 71.0, 97.0)) - 0.5) / 255.0;
    vec3 color = linearToSrgb(clamp(src.rgb + dither, vec3(0.0), vec3(1.0)));

    vec3 glow = (textureLod(glow2, INPUT_UV, 0.0).rgb
               + textureLod(glow3, INPUT_UV, 0.0).rgb
               + textureLod(glow4, INPUT_UV, 0.0).rgb
               + textureLod(glow5, INPUT_UV, 0.0).rgb) * glowIntensity;
    glow = linearToSrgb(clamp(glow, vec3(0.0), vec3(1.0)));
    color = max(color + glow - color * glow, vec3(0.0));

    color = mix(vec3(0.5), color, adjustmentContrast);
    color = mix(vec3(dot(vec3(1.0), color) * 0.3333333), color, adjustmentSaturation);

    if (vignetteOn > 0.5) {
        vec2 uv = INPUT_UV * (1.0 - INPUT_UV.yx);
        float vig = pow(max(uv.x * uv.y * vignetteStrength, 0.0), vignetteRadius);
        color = mix(vec3(0.2158605) * (vig * vig), color, vig);
    }
    FRAGCOLOR = vec4(color, src.a);
}
