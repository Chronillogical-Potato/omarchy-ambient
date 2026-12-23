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

void MAIN()
{
    int i = INSTANCE_INDEX;
    vec3 a, b;
    float thick;
    if (i < 384) {
        vec4 u, v, o;
        sheet(i / 16, u, v, o);
        vec4 c = o + v * (-1.0 + float(i % 16) * 2.0 / 15.0);
        a = fold(c - u);
        b = fold(c + u);
        thick = 0.024 * length(b - a) * 0.5;
        tint = mix(sky.rgb, mix(hueD.rgb, hueF.rgb, 0.35), 0.22);
        shine = 0.0;
    } else {
        // The hypercube's own 32 edges, lit.
        int e = i - 384, k = e / 8, bit = e % 8;
        vec4 c = vec4(0.0);
        int at = 0;
        for (int j = 0; j < 4; ++j) if (j != k) { c += axis(j) * (float((bit >> at) & 1) * 2.0 - 1.0); ++at; }
        a = fold(c - axis(k));
        b = fold(c + axis(k));
        thick = 0.9 + moving * 0.8;
        tint = k == 0 ? hueA.rgb : (k == 1 ? hueC.rgb : (k == 2 ? hueB.rgb : hueD.rgb));
        shine = 1.9 + moving * 1.4 + kick * 1.8;
    }
    vec3 n;
    // Thinned away where it would cross the lens: by its nearest point, not by its ends.
    vec3 span = b - a;
    vec3 nearest = a + span * clamp(dot(CAMERA_POSITION - a, span) / max(dot(span, span), 1e-4), 0.0, 1.0);
    float camNear = smoothstep(40.0, 130.0, distance(nearest, CAMERA_POSITION) - thick);
    if (i >= 384) {
        float edgeWave = 0.4 + 0.6 * sin(length(a + b) * 0.015 - time * 2.5);
        shine = 1.9 + moving * 1.4 + kick * 0.9 * edgeWave;
    }
    world = beam(a, b, thick * camNear, VERTEX, NORMAL, n);
    face = n;
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
