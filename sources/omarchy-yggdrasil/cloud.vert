VARYING vec2 spot;
VARYING vec4 trait;
VARYING vec3 world;

float hash(float n) { return fract(sin(n * 12.9898 + 1.7) * 43758.5453); }

// Clouds the tree stands among: behind it when `side` is -1, dark ones between it
// and the eye when it is 1.
void MAIN()
{
    float i = float(INSTANCE_INDEX) + (side > 0.0 ? 40.0 : 0.0), a = hash(i), b = hash(i + 0.31), c = hash(i + 0.67), e = hash(i + 0.93);
    float u = (i * 2.39996) + time * floor(3.0 + 4.0 * c) * 0.001;
    vec3 p = side < 0.0 ? vec3(cos(u) * mix(26.0, 62.0, a), mix(-20.0, 42.0, b), -18.0 - 30.0 * c)
                        : vec3((mod(i, 2.0) < 0.5 ? -1.0 : 1.0) * mix(26.0, 46.0, a), mix(-18.0, 26.0, b), 14.0 + 20.0 * c);
    if (side > 0.0) p.x += sin(u * 3.0) * 4.0;
    float size = side < 0.0 ? mix(13.0, 27.0, e) : mix(9.0, 17.0, e);
    // Turned with the eye, so they never show their edge.
    p.xz = mat2(cos(turn), -sin(turn), sin(turn), cos(turn)) * p.xz;
    vec3 right = normalize(cross(CAMERA_DIRECTION, vec3(0.0, 1.0, 0.0))), up = cross(right, CAMERA_DIRECTION);
    spot = VERTEX.xy * 0.02;
    world = p + (right * spot.x * 1.35 + up * spot.y) * size;
    trait = vec4(a, b, i, distance(CAMERA_POSITION, p));
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
