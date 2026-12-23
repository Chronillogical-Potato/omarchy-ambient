VARYING vec3 glow;

float hash(float n) { return fract(sin(n * 12.9898) * 43758.5453); }

const float LAP = 6283.1853;    // scene.loop: `time` starts over here
void MAIN()
{
    float i = float(INSTANCE_INDEX);
    float a = hash(i), b = hash(i + 0.37), c = hash(i + 0.71);
    float life = fract(time * floor((0.045 + a * 0.07) * LAP + 0.5) / LAP + b);
    // Wide on the water, narrowing to the mark, winding as they climb.
    float reach = mix(60.0 + 360.0 * b, 20.0 + 70.0 * c, smoothstep(0.0, 0.85, life)) * (1.0 + burst * 1.4);
    float angle = a * 6.2832 + time * floor((0.12 + c * 0.2) * 1000.0 + 0.5) * 0.001 + life * 3.2;
    vec3 at = vec3(cos(angle) * reach, life * (150.0 + c * 130.0) + sin(time * 0.8 + b * 40.0) * 5.0, sin(angle) * reach);
    float size = (0.5 + a * a * 1.7) * smoothstep(0.0, 0.08, life) * smoothstep(1.0, 0.75, life);
    float roll = time * floor((1.0 + c * 2.0) * 1000.0 + 0.5) * 0.001 + a * 9.0, s = sin(roll), k = cos(roll);
    vec3 v = VERTEX * 0.01 * size;
    v = vec3(v.x * k - v.y * s, v.x * s + v.y * k, v.z);
    v.y *= 1.0 + life * 2.0;
    vec3 hue = c < 0.4 ? hueA.rgb : (c < 0.7 ? hueC.rgb : hueB.rgb);
    float flicker = 0.7 + 0.3 * sin(time * 7.0 + b * 60.0);
    glow = mix(hue * (1.6 + burst * 2.0) * flicker, hue * 0.75, light);
    POSITION = VIEWPROJECTION_MATRIX * vec4(at + v, 1.0);
}
