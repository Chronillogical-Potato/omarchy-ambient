VARYING vec2 spot;
VARYING vec2 trait;
float hash(float n) { return fract(sin(n * 12.9898 + 1.7) * 43758.5453); }
// Sparks that rise from the roots to the crown and go out.
void MAIN()
{
    float i = float(INSTANCE_INDEX), a = hash(i), b = hash(i + 0.31), c = hash(i + 0.67);
    float t = fract(b + time * floor(60.0 + 110.0 * c) / 6283.1853);
    float u = a * 6.2832 + t * (2.0 + 3.0 * c), r = mix(3.0, 30.0, c * c) * (0.55 + 0.75 * abs(t * 2.0 - 0.8));
    vec3 p = vec3(cos(u) * r, mix(-16.0, 42.0, t), sin(u) * r);
    p += vec3(sin(time * 0.9 + i), 0.0, cos(time * 0.8 + i * 1.7)) * 0.7;
    float away = distance(CAMERA_POSITION, p);
    vec3 right = normalize(cross(CAMERA_DIRECTION, vec3(0.0, 1.0, 0.0))), up = cross(right, CAMERA_DIRECTION);
    spot = VERTEX.xy * 0.02;
    trait = vec2(a, smoothstep(0.0, 0.15, t) * smoothstep(1.0, 0.75, t) * smoothstep(1.5, 6.0, away));
    POSITION = VIEWPROJECTION_MATRIX * vec4(p + (right * spot.x + up * spot.y) * (0.10 + 0.14 * b) * (1.0 + kick), 1.0);
}
