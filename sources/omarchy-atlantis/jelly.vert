VARYING vec3 world;
VARYING vec3 turned;
VARYING vec4 bell;

float hash(float n) { return fract(sin(n * 12.9898 + 1.7) * 43758.5453); }

// How loud the music is at t, from its lowest band (0) to its highest (1).
float heard(float t)
{
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i / 4][i % 4], spectrum[j / 4][j % 4], b - float(i));
}

void MAIN()
{
    float i = float(INSTANCE_INDEX);
    vec3 q = VERTEX * 0.02;
    float beat_ = time * floor((1.1 + 0.4 * hash(i)) * 2400.0 + 0.5) / 2400.0 + i * 1.7, push = pow(0.5 + 0.5 * sin(beat_), 2.0);
    float a = atan(q.z, q.x), size = (1.7 + 1.6 * hash(i + 0.6)) * (1.0 + kick * 0.12), rim = length(q.xz);
    // The lower half hangs down as a fringe of arms.
    float arms = pow(abs(sin(a * 4.0 + i)), 0.6);
    vec3 p = vec3(q.x, q.y * 0.75, q.z) * vec3(1.0 + 0.16 * (1.0 - push), 1.0, 1.0 + 0.16 * (1.0 - push));
    if (q.y < 0.0) {
        float t = 1.0 - rim, keep = mix(1.0, 0.42 + 0.25 * arms, smoothstep(0.0, 0.3, t));
        p = vec3(cos(a) * keep, -t * (2.2 + 1.6 * arms), sin(a) * keep);
        p.x += sin(time * 1.4 + t * 5.0 + i) * 0.22 * t;
        p.z += cos(time * 1.2 + t * 4.0 + i) * 0.22 * t;
    }
    vec3 at = vec3(sin(i * 2.4 + time * 0.02) * (30.0 + 26.0 * hash(i + 0.2)), 24.0 + 24.0 * hash(i + 0.8), cos(i * 2.4 + time * 0.02) * 34.0 - 30.0);
    at.y += sin(beat_ - 0.9) * 0.6 + sin(time * 0.17 + i) * 5.0;
    world = at + p * size;
    turned = normalize(vec3(q.x, max(q.y, 0.0) + 0.1, q.z));
    bell = vec4(a, q.y, i, push * 0.35 + heard(hash(i + 0.35)) * 1.1 + 5.0 / (4.0 + 0.06 * dot(at - lamp, at - lamp)));
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
