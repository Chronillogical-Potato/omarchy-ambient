VARYING vec3 own;
void MAIN()
{
    vec3 line = mix(sky.rgb * 0.2, mix(ink.rgb, hueA.rgb, 0.2), light);
    vec3 body = mix(mix(ink.rgb, sky.rgb, 0.05), vec3(1.0), light);
    vec3 col = mix(body, line, max(smoothstep(1.35, 1.5, abs(own.z) - own.x * 0.4), smoothstep(-1.0, -1.1, own.x)));
    if (own.x > 1.55 && own.x < 1.8) col = hueE.rgb;
    if (own.x > 1.8) col = line;
    FRAGCOLOR = vec4(col, 1.0);
}
