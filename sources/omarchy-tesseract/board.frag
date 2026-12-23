VARYING vec3 world;
VARYING vec3 face;
VARYING vec3 tint;
VARYING float shine;

void MAIN()
{
    vec3 n = normalize(face);
    float dl = dot(world, world);
    float far = distance(CAMERA_POSITION, world);
    float lamp = (0.35 + 0.65 * abs(dot(n, normalize(-world)))) * 9000.0 / (dl + 7000.0);
    vec3 col = tint * (0.10 + lamp * 1.3) + tint * shine;
    vec3 paper = mix(tint * 0.9, sky.rgb, shine > 0.0 ? 0.0 : 0.35);
    float haze = 1.0 - exp(-far * 0.0021);
    col = mix(col, sky.rgb * 0.35 + hueA.rgb * 0.02, haze * (1.0 - min(shine, 1.0) * 0.6));
    FRAGCOLOR = vec4(mix(col, mix(paper, sky.rgb, haze * 0.7), light), 1.0);
}
