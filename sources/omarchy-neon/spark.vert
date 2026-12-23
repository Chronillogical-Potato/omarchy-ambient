VARYING vec3 glow;

float hash(float n) { return fract(sin(n * 12.9898 + 1.7) * 43758.5453); }

void MAIN()
{
    float i = float(INSTANCE_INDEX) + floor(from.x * 3.0);
    float a = hash(i) * 6.2832, b = hash(i + 0.4), late = hash(i + 0.8) * 0.5;
    float t = max(age - late, 0.0);
    vec3 kick = vec3(cos(a) * (6.0 + 22.0 * b), 6.0 + 24.0 * hash(i + 0.6), 6.0 + 20.0 * abs(sin(a)));
    vec3 at = from + kick * t + vec3(0.0, -46.0 * t * t, 0.0);
    // One bounce off the street.
    if (at.y < 0.0) at.y = -at.y * 0.3;
    vec3 way = normalize(kick + vec3(0.0, -92.0 * t, 0.0));
    float life = step(late, age) * smoothstep(1.7, 0.6, t);
    vec3 side = normalize(cross(way, CAMERA_DIRECTION));
    vec3 q = VERTEX * 0.01;
    glow = mix(mix(hueD.rgb, vec3(1.0), 0.5) * 4.0, hueD.rgb, light) * life;
    POSITION = VIEWPROJECTION_MATRIX * vec4(at + (way * q.y * 2.2 + side * q.x * 0.22) * life, 1.0);
}
