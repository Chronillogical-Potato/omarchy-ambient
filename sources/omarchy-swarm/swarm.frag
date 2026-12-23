VARYING vec3 world;
VARYING vec3 turned;
VARYING vec3 hue;
VARYING float heat;

void MAIN()
{
    vec3 n = normalize(turned);
    vec3 toEye = normalize(CAMERA_POSITION - world);
    vec3 key = normalize(vec3(0.45, 0.8, 0.55));
    float lit = 0.28 + 0.62 * max(dot(n, key), 0.0) + 0.18 * max(dot(n, vec3(-0.7, -0.2, 0.4)), 0.0);
    float spec = pow(max(dot(reflect(-key, n), toEye), 0.0), 26.0);
    float rim = pow(1.0 - max(dot(n, toEye), 0.0), 3.0);
    vec3 col = hue * lit + hue * heat * 1.05 + vec3(spec) * 0.45 + mix(hueC.rgb, hueB.rgb, n.y * 0.5 + 0.5) * rim * 0.35;
    vec3 paper = mix(hue, ink.rgb, 0.08) * (0.55 + 0.6 * lit) + vec3(spec) * 0.3;
    // Far cubes sink into the sky.
    float far = smoothstep(420.0, 1000.0, distance(world, CAMERA_POSITION));
    FRAGCOLOR = vec4(mix(mix(col, paper, light), sky.rgb, far * 0.75), 1.0);
}
