VARYING vec2 spot;
VARYING float far;

void MAIN()
{
    vec3 c = mix(mix(hueA.rgb, vec3(1.0), 0.5), mix(hueF.rgb, hueD.rgb, 0.5), smoothstep(0.1, 0.7, far));
    FRAGCOLOR = vec4(c * 2.0 * rev * (1.0 - far), 1.0);
}
