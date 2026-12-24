VARYING vec2 spot;
VARYING vec4 trait;

float heard(float t)
{
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i / 4][i % 4], spectrum[j / 4][j % 4], b - float(i));
}

void MAIN()
{
    float id = UV1.x, far = UV1.y, r = fract(id * 13.7), q = fract(id * 91.3);
    float open = smoothstep(id * 0.75, id * 0.75 + 0.25, leafy);
    float loud = heard(q);
    vec4 w = (vec4(far) - ages * 34.0 + 2.0) * 0.22;
    float wave = dot(exp(-w * w) * exp(-ages * 0.55), vec4(1.0));
    vec3 p = VERTEX;
    // A gust takes them around the tree and home again.
    float away = gust * smoothstep(0.0, 0.5, gust - 0.35 * r + 0.1);
    float turn = away * (1.1 + 1.9 * r);
    p.xz = mat2(cos(turn), sin(turn), -sin(turn), cos(turn)) * p.xz * (1.0 + 0.55 * away * q);
    p.y += away * (sin(id * 60.0 + time * 1.2) * 5.0 + 3.0 * r);
    p += vec3(sin(time * 0.7 + id * 50.0), cos(time * 0.9 + id * 70.0), sin(time * 0.5 + id * 90.0)) * (0.10 + away);
    float size = (r > 0.93 ? 0.72 : 0.17 + 0.27 * q) * open * smoothstep(5.0, 17.0, distance(CAMERA_POSITION, p)) * (1.0 + 0.5 * loud + 0.7 * wave);
    vec3 right = normalize(cross(CAMERA_DIRECTION, vec3(0.0, 1.0, 0.0))), up = cross(right, CAMERA_DIRECTION);
    float tilt = sin(time * 0.6 + id * 30.0) * 0.3;
    right = normalize(right + CAMERA_DIRECTION * sin(time * 0.8 + id * 77.0) * 0.8);
    vec2 c = mat2(cos(tilt), sin(tilt), -sin(tilt), cos(tilt)) * UV0;
    spot = UV0;
    float blink = 0.5 + 0.5 * sin(time * (0.9 + floor(q * 900.0) * 0.001) + id * 200.0);
    trait = vec4(id, 0.55 + 0.75 * blink * blink + 1.1 * loud + 1.3 * wave, far, distance(CAMERA_POSITION, p));
    POSITION = VIEWPROJECTION_MATRIX * vec4(p + (right * c.x + up * c.y) * size, 1.0);
}
