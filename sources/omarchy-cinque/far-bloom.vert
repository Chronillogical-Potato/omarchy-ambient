VARYING vec2 spot;
VARYING vec3 world;
VARYING vec3 turned;
VARYING vec3 trait;

float heard(float t)
{
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i / 4][i % 4], spectrum[j / 4][j % 4], b - float(i));
}

void MAIN()
{
    float id = UV1.x;
    float loud = heard(fract(id * 3.7));
    float size = (0.60 + 0.34 * fract(id * 13.7)) * thick * (1.0 + loud * 0.45);
    vec3 p = VERTEX;
    vec3 n = normalize(NORMAL + 0.25 * vec3(sin(time * 2.0 + id * 40.0), cos(time * 1.6 + id * 60.0), 0.0) * (0.4 + wind));
    vec3 a = normalize(cross(n, vec3(0.13, 1.0, 0.07))), b = cross(n, a);
    float turn = id * 50.0, c = cos(turn), s = sin(turn);
    vec2 q = vec2(c * UV0.x - s * UV0.y, s * UV0.x + c * UV0.y);
    vec3 local = p + (a * q.x + b * q.y) * size;
    world = (MODEL_MATRIX * vec4(local, 1.0)).xyz;
    turned = normalize(mat3(MODEL_MATRIX) * n);
    spot = UV0;
    trait = vec3(id, loud, clamp((p.y - 14.0) / 30.0, 0.0, 1.0));
    POSITION = MODELVIEWPROJECTION_MATRIX * vec4(local, 1.0);
}
