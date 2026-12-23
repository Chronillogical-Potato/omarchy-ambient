VARYING vec2 spot;
VARYING vec3 world;
VARYING vec3 turned;
VARYING vec3 trait;

void MAIN()
{
    float id = UV1.x;
    vec3 n = normalize(NORMAL + vec3(sin(id * 91.0), cos(id * 57.0), sin(id * 33.0)) * 0.7);
    vec3 a = normalize(cross(n, vec3(0.13, 1.0, 0.07))), b = cross(n, a);
    float turn = id * 60.0 + sin(time * 1.4 + id * 40.0) * 0.12 * (0.5 + wind), c = cos(turn), s = sin(turn);
    vec2 q = vec2(c * UV0.x - s * UV0.y, s * UV0.x + c * UV0.y) * 0.105 * UV1.y;
    VERTEX += a * q.x + b * q.y;
    world = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
    turned = n;
    spot = UV0;
    trait = vec3(id, NORMAL.y, 0.0);
}
