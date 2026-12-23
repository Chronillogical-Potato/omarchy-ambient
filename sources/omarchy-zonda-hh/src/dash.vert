VARYING vec3 tone;
VARYING vec2 spot;

@track
void MAIN()
{
    // Rain and light that the speed draws into lines around the car.
    float i = float(INSTANCE_INDEX), a = hash(i * 1.7) * 6.2831853, r = 3.4 + 9.0 * hash(i * 2.3 + 9.0), len = 0.25 + 2.6 * rise.z * (0.5 + hash(i * 3.1));
    float x = mod(hash(i * 5.9 + 3.0) * 140.0 - passed, 140.0) - 50.0;
    vec2 m = middle(x), v = VERTEX.xy / 100.0;
    vec3 p = vec3(x + v.x * len, 0.25 + abs(sin(a)) * r * 0.75 + m.y, cos(a) * r + m.x + here.w), to = normalize(CAMERA_POSITION - p), up = normalize(cross(vec3(1.0, 0.0, 0.0), to));
    float far = length(CAMERA_POSITION - p);
    VERTEX = p + up * v.y * (0.012 + far * 0.0008);
    spot = v;
    tone = mix(gas(pick(floor(hash(i * 7.7) * 4.0))), vec3(1.0), 0.25) * smoothstep(1.2, 4.0, far) * smoothstep(70.0, 25.0, far) * smoothstep(0.35, 1.1, rise.z) * (0.16 + 0.35 * nitro + 0.2 * treble);
    POSITION = VIEWPROJECTION_MATRIX * vec4(VERTEX, 1.0);
}
