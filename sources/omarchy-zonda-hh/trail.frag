VARYING vec2 spot;
VARYING float clear;

void MAIN()
{
    float a = min(abs(spot.y - 0.5) * 2.0, 1.0), body_ = (1.0 - a) * (1.0 - a);
    float s = smoothstep(0.0, 0.02, spot.x) * exp(-spot.x * 3.4) * (1.0 - smoothstep(0.7, 1.0, spot.x)) * smoothstep(0.35, 0.9, rise.z) * (0.40 + 0.9 * rise.w + 0.6 * nitro + 0.3 * kick) * mix(1.0, 0.75, light) * clear;
    vec3 c = (vec3(1.0, 0.045, 0.03) + vec3(1.0, 0.5, 0.4) * pow(1.0 - a, 6.0) * 0.6) * body_ * s;
    FRAGCOLOR = vec4(c, light * body_ * s * 0.8);
}
