VARYING vec2 spot;
VARYING vec4 which;
VARYING float far;

@common
void MAIN()
{
    float hue = floor(which.x + 0.5), d = length(max(abs(spot) - vec2(1.85, 0.72), 0.0)), dark = 1.0 - smoothstep(0.0, 0.45, d), fade = smoothstep(200.0, 80.0, far) * which.w;
    vec3 tube = gas(hue < 4.0 ? pick(hue) : hue < 5.0 ? hueE.rgb : hue < 6.0 ? hueD.rgb : mix(hueA.rgb, hueE.rgb, 0.5));
    vec2 edge = smoothstep(vec2(4.6, 2.6), vec2(2.8, 1.4), abs(spot + vec2(1.0, 0.0)) - vec2(1.0, 0.0));
    vec3 c = tube * exp(-d * d * 2.6) * (0.34 + 0.4 * bass + 0.6 * which.z) * mix(1.0, 0.4, light);
    vec2 t = vec2((spot.x + 3.0) * 0.6, spot.y * 0.75);
    c += vec3(1.0, 0.05, 0.03) * exp(-dot(t, t)) * smoothstep(-1.6, -2.7, spot.x) * (0.22 + 0.9 * which.y) * mix(1.0, 0.5, light);
    FRAGCOLOR = vec4(c * edge.x * edge.y, dark * 0.85) * fade;
}
