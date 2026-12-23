VARYING vec3 world;
VARYING vec3 face;
VARYING vec3 tint;
VARYING float shine;

float hash(float n) { return fract(sin(n * 12.9898 + 4.1) * 43758.5453); }

// The hypercube turned in 4D, then seen from a point along w: what is nearer
// in the fourth dimension comes out larger, like anything nearer does.
vec3 fold(vec4 p)
{
    p = turn * p;
    return p.xyz * 330.0 / (2.35 - p.w);
}
vec4 axis(int k) { return vec4(k == 0 ? 1.0 : 0.0, k == 1 ? 1.0 : 0.0, k == 2 ? 1.0 : 0.0, k == 3 ? 1.0 : 0.0); }

// Face f of 24: which two axes it spans, and where it sits on the other two.
void sheet(int f, out vec4 u, out vec4 v, out vec4 at)
{
    int pair = f / 4;
    int a = pair < 3 ? 0 : (pair < 5 ? 1 : 2);
    int b = pair == 0 ? 1 : (pair == 1 || pair == 3 ? 2 : 3);
    int c = -1, d = -1;
    for (int k = 0; k < 4; ++k) if (k != a && k != b) { if (c < 0) c = k; else d = k; }
    // Rows are stacked along y wherever the face has one.
    u = axis(a == 1 ? b : a);
    v = axis(a == 1 ? a : b);
    float s = float(f % 2) * 2.0 - 1.0, t = float((f / 2) % 2) * 2.0 - 1.0;
    at = axis(c) * s + axis(d) * t;
}
vec3 trio(float y) { return mix(mix(hueC.rgb, hueA.rgb, smoothstep(0.0, 0.55, y)), hueB.rgb, smoothstep(0.55, 1.0, y)); }

// A box from a to b, `thick` across.
vec3 beam(vec3 a, vec3 b, float thick, vec3 vertex, vec3 normal, out vec3 n)
{
    vec3 d = b - a;
    vec3 f = normalize(d + 1e-4);
    vec3 s = normalize(cross(f, abs(f.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0)));
    vec3 t = cross(s, f);
    n = s * normal.x + t * normal.y + f * normal.z;
    return (a + b) * 0.5 + d * vertex.z * 0.01 + (s * vertex.x + t * vertex.y) * 0.01 * thick;
}

// How loud the music is at t, from its lowest band (0) to its highest (1).
float heard(float t)
{
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i / 4][i % 4], spectrum[j / 4][j % 4], b - float(i));
}

void MAIN()
{
    // Each thread is one point of the room, followed for a moment along an
    // axis of the hypercube, most often the fourth.
    float i = float(INSTANCE_INDEX);
    vec4 p = vec4(hash(i), hash(i + 0.2), hash(i + 0.4), hash(i + 0.6)) * 2.0 - 1.0;
    float pick = hash(i + 0.8);
    int k = pick < 0.55 ? 3 : int((pick - 0.55) / 0.15);
    float t = fract(hash(i + 0.9) + time * floor((0.05 + 0.09 * hash(i + 0.1)) * 6283.1853 + 0.5) / 6283.1853);
    float long_ = 0.10 + 0.45 * hash(i + 0.3) * (1.0 + moving);
    p -= p * axis(k);
    float at = t * (2.0 + long_) - 1.0;
    vec3 a = fold(p + axis(k) * clamp(at - long_, -1.0, 1.0)), b = fold(p + axis(k) * clamp(at, -1.0, 1.0));
    vec3 n;
    float near = smoothstep(60.0, 150.0, min(distance(a, CAMERA_POSITION), distance(b, CAMERA_POSITION)));
    world = beam(a, b, 0.34 * near, VERTEX, NORMAL, n);
    face = n;
    float c = hash(i + 0.55);
    tint = c < 0.4 ? hueD.rgb : (c < 0.6 ? hueA.rgb : (c < 0.8 ? hueC.rgb : hueB.rgb));
    shine = (1.9 + 1.4 * moving + heard(hash(i + 0.65)) * 2.2) * near;
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
