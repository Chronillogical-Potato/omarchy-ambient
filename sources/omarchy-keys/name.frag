VARYING vec3 world;
VARYING vec3 turned;
VARYING vec3 hue;
VARYING float heat;

void MAIN()
{
    vec3 n = normalize(turned), toEye = normalize(CAMERA_POSITION - world);
    vec3 key = normalize(vec3(0.3, 0.8, 0.6));
    float lit = 0.35 + 0.65 * max(dot(n, key), 0.0);
    float rim = pow(1.0 - max(dot(n, toEye), 0.0), 3.0);
    vec3 col = hue * (lit * 0.6 + heat) + mix(hueC.rgb, hueB.rgb, 0.5 + 0.5 * n.y) * rim * 0.4;
    vec3 paper = mix(hue, ink.rgb, 0.10) * (0.55 + 0.55 * lit) + vec3(0.10) * min(heat, 2.0);
    FRAGCOLOR = vec4(mix(col, paper, light), 1.0);
}
