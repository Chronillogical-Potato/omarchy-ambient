VARYING vec3 world;
VARYING vec3 turned;
VARYING vec2 along;
void MAIN()
{
    vec3 n = normalize(turned), toEye = normalize(CAMERA_POSITION - world);
    float edge = pow(1.0 - max(dot(n, toEye), 0.0), 2.0);
    float run = pow(0.5 + 0.5 * sin((world.x - world.y) * 1.1 - time * 2.0), 6.0);
    vec3 hot = mix(mix(hueG.rgb, hueY.rgb, 0.45), vec3(1.0), 0.35);
    vec3 col = mix(sky.rgb * 0.5, hueG.rgb, 0.12) + mix(hueG.rgb, hueY.rgb, 0.5) * (edge * 0.7 + 0.25 * step(0.25, along.y));
    col += hot * (0.18 * run + shine * (1.25 + 0.5 * run + 0.6 * kick)) * mix(1.0, 0.30, smoothstep(0.2, 0.9, along.y));
    vec3 drawn = mix(ink.rgb, hueG.rgb, 0.25 + 0.6 * shine) * (0.8 + 0.2 * n.z);
    FRAGCOLOR = vec4(mix(col, drawn, light), 1.0);
}
