VARYING vec2 spot;
VARYING vec3 world;
VARYING vec3 turned;
VARYING vec3 trait;

// How loud the music is at t, from its lowest band (0) to its highest (1).
float heard(float t)
{
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i / 4][i % 4], spectrum[j / 4][j % 4], b - float(i));
}

void MAIN()
{
    float id = UV1.x;
    float size = (0.60 + 0.34 * fract(id * 13.7)) * thick;
    float loud = heard(fract(id * 3.7));
    vec3 p = VERTEX, at = (MODEL_MATRIX * vec4(p, 1.0)).xyz;
    // Where a hand has been some are gone, until they grow back.
    float gone = 0.0;
    for (int i = 0; i < 8; ++i) {
        vec4 b = i < 4 ? brushA[i] : brushB[i - 4];
        vec3 d = at - b.xyz;
        gone = max(gone, b.w * exp(-dot(d, d) * 2.2));
    }
    size *= 1.0 - smoothstep(0.0, 0.12, gone * 0.85 - fract(id * 7.31));
    // Those under the pointer tremble.
    vec3 h = at - hand.xyz;
    float close = hand.w * exp(-dot(h, h) * 3.0);
    p += vec3(sin(time * 41.0 + id * 90.0), cos(time * 37.0 + id * 70.0), sin(time * 33.0 + id * 50.0)) * 0.7 * close;
    vec3 n = normalize(NORMAL + 0.25 * vec3(sin(time * 2.0 + id * 40.0), cos(time * 1.6 + id * 60.0), 0.0) * (0.4 + wind + close * 3.0));
    vec3 a = normalize(cross(n, vec3(0.13, 1.0, 0.07))), b = cross(n, a);
    float turn = id * 50.0, c = cos(turn), s = sin(turn);
    vec2 q = vec2(c * UV0.x - s * UV0.y, s * UV0.x + c * UV0.y);
    size *= 1.0 + loud * 0.45;
    VERTEX = p + (a * q.x + b * q.y) * size;
    world = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
    turned = normalize(mat3(MODEL_MATRIX) * n);
    spot = UV0;
    trait = vec3(id, loud, clamp((p.y - 14.0) / 30.0, 0.0, 1.0));
}
