VARYING vec3 world;
VARYING vec3 turned;
VARYING vec2 trait;

float waves(float d)
{
    vec4 q = (vec4(d) - ages * 34.0 + 2.0) * 0.28;
    vec4 w = exp(-q * q) * exp(-ages * 0.55);
    return w.x + w.y + w.z + w.w;
}

void MAIN()
{
    float d = abs(trait.x);
    if (d > grown - 1.0) discard;
    // The fire inside, seen between the fibers.
    vec3 hue = mix(hueG.rgb, hueC.rgb, smoothstep(9.0, 28.0, d));
    float grain = 0.6 + 0.4 * sin(atan(turned.x, turned.z) * 9.0 + d * 0.7 + sin(d * 1.7));
    float glow = (exp(-max(d - 4.0, 0.0) * 0.16) * (1.1 + 0.6 * bass) * grain + waves(d) * 0.5) * power;
    vec3 col = sky.rgb * 0.22 + mix(hue, hueY.rgb, 0.45 * exp(-d * 0.12)) * glow;
    col = mix(col, mix(mix(ink.rgb, hue, 0.45), hue, clamp(glow, 0.0, 0.8)) * 0.8, light);
    FRAGCOLOR = vec4(col, 1.0);
}
