VARYING vec3 world;
VARYING vec3 turned;
VARYING vec2 spot;
VARYING vec4 trait;
VARYING vec3 glow;
VARYING float inward;

void MAIN()
{
    vec3 n = normalize(turned), toEye = normalize(CAMERA_POSITION - world);
    vec3 key = normalize(vec3(-0.45, 0.85, 0.35));
    int tone = int(trait.z + 0.5);
    vec3 own = tone == 0 ? mix(sky.rgb, ink.rgb, mix(0.13, 0.02, light))
             : tone == 1 ? mix(sky.rgb, ink.rgb, mix(0.05, 0.22, light))
             : tone == 2 ? hueA.rgb : tone == 3 ? hueB.rgb : tone == 4 ? hueE.rgb : mix(sky.rgb, hueC.rgb, mix(0.32, 0.5, light));
    float lit = 0.34 + 0.75 * max(dot(n, key), 0.0);
    float spec = pow(max(dot(reflect(-key, n), toEye), 0.0), 38.0);
    float rim = pow(1.0 - max(dot(n, toEye), 0.0), 3.0);
    // Darker toward the skirt, where the neighbours stand.
    float deep = smoothstep(-2.0, 8.0, world.y);
    vec3 col = own * lit * mix(0.25, 1.0, deep) + vec3(spec) * 0.35 + mix(hueC.rgb, hueB.rgb, 0.5 + 0.5 * n.x) * rim * 0.30;
    col += glow * mix(1.25, 0.32, deep) * mix(1.0, 0.45, light);

    // The legend, shining through.
    if (inward > 0.4) {
        vec2 q = spot / 12.0;
        if (tone == 2) {
            vec2 uv = vec2(q.x, -q.y) * 0.66 + 0.5;
            float m = all(lessThan(abs(q), vec2(0.62))) ? texture(mask, uv).r : 0.0;
            col = mix(col, mix(sky.rgb * 0.4, vec3(1.0), light), m);
        } else if (all(lessThan(abs(q), vec2(0.98)))) {
            float id = floor(trait.y + 0.5);
            vec2 cell = vec2(mod(id, 8.0), floor(id / 8.0));
            vec2 uv = (cell + clamp(q * 0.5 + 0.5, 0.01, 0.99)) / 8.0;
            float m = texture(legend, uv).r;
            vec3 letter = tone == 3 || tone == 4 ? mix(sky.rgb * 0.4, vec3(1.0), light) : mix(ink.rgb * 0.9 + glow * 1.6, ink.rgb, light);
            col = mix(col, letter, m);
        }
    }
    FRAGCOLOR = vec4(col, 1.0);
}
