VARYING vec4 tint;

float hash(float n) { return fract(sin(n * 12.9898 + 1.7) * 43758.5453); }

void MAIN()
{
    float i = float(INSTANCE_INDEX);
    float a = hash(i), b = hash(i + 0.31), c = hash(i + 0.67);
    // A box of rain in front of the wall, wide enough for any look around.
    float z = 2.0 + pow(c, 0.8) * 150.0;
    float fall = 95.0 + 40.0 * hash(i + 0.9);
    float y = 82.0 - fract(b + time * floor(fall / 84.0 * 6283.1853 + 0.5) / 6283.1853) * 84.0;
    vec3 at = vec3((a - 0.5) * 260.0 + (82.0 - y) * 0.07, y, z);
    float away = distance(at, eye);
    float on = step(hash(i + 0.17), 0.25 + rain * 0.75) * smoothstep(6.0, 22.0, away);
    vec3 v = VERTEX * 0.01 * vec3(0.05 + away * 0.0004, 3.6 + 2.4 * rain, 0.05) * on;
    v.x -= v.y * 0.07;
    // Lit by the sign as it passes in front of it.
    vec3 hue = mix(mix(hueB.rgb, hueA.rgb, smoothstep(-60.0, 5.0, at.x)), hueC.rgb, smoothstep(5.0, 60.0, at.x));
    float near = exp(-z * 0.022) * exp(-abs(y - 40.0) * 0.022);
    tint = vec4(mix(ink.rgb, hue, 0.35 + 0.6 * near), mix(0.10 + 0.5 * near + flash * 0.5, 0.05 + 0.10 * near, light));
    POSITION = VIEWPROJECTION_MATRIX * vec4(at + v, 1.0);
}
