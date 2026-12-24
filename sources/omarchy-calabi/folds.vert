VARYING vec3 at;
VARYING vec3 out_;
VARYING vec2 place;
VARYING float wall;
VARYING float back;
VARYING float pane;
VARYING float open_;
VARYING float pulse;
VARYING float which;
VARYING float loud;

float heard(float t)
{
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i / 4][i % 4], spectrum[j / 4][j % 4], b - float(i));
}
// z to the power 2/n, in the k-th of its n branches.
vec2 root(vec2 z, float k)
{
    float r = pow(max(length(z), 1e-5), 2.0 / degree), a = (atan(z.y, z.x) * 2.0 + 6.2831853 * k) / degree;
    return r * vec2(cos(a), sin(a));
}
// One of the n * n sheets of z1^n + z2^n = 1, which has four dimensions, turned in them
// and seen from three.
vec3 curled(vec2 m, float k1, float k2)
{
    float x = m.x, y = (m.y * 0.5 + 0.5) * 1.5707963, ch = cosh(x), sh = sinh(x);
    vec2 a = root(vec2(ch * cos(y), sh * sin(y)), k1), b = root(vec2(ch * sin(y), -sh * cos(y)), k2);
    vec4 q = vec4(a.x, b.x, a.y, b.y);
    q.zw = mat2(cos(alpha), sin(alpha), -sin(alpha), cos(alpha)) * q.zw;
    q.xw = mat2(cos(beta), sin(beta), -sin(beta), cos(beta)) * q.xw;
    return q.xyz * (1.0 + 0.22 * q.w);
}
vec3 sheet_(vec2 m, float k1, float k2, float n, float e)
{
    float count = degree * degree, layer = (n + 0.5) / count - 0.5;
    vec3 flat_ = vec3(m * 1.36, -layer * 0.72 * (1.0 + 0.35 * bass));
    // On its way it swells, so that no two cross as sheets of paper would.
    vec3 p = mix(flat_, curled(m, k1, k2) * big, e);
    return p * (1.0 + 0.16 * sin(e * 3.1415926));
}

void MAIN()
{
    float n = float(INSTANCE_INDEX), k1 = floor(n / degree + 0.001), k2 = n - k1 * degree, count = degree * degree;
    vec2 m = VERTEX.xy; which = k1 + k2 * 2.0;
    loud = heard(fract(n * 0.381966));
    // One after another they leave.
    float e = clamp(fold * 1.55 - 0.55 * n / count, 0.0, 1.0); e = e * e * e * (e * (e * 6.0 - 15.0) + 10.0); open_ = e;
    vec3 p = sheet_(m, k1, k2, n, e);
    vec2 s = vec2(m.x > 0.0 ? -0.012 : 0.012, m.y > 0.0 ? -0.012 : 0.012);
    vec3 u = (sheet_(m + vec2(s.x, 0.0), k1, k2, n, e) - p) * sign(s.x), v = (sheet_(m + vec2(0.0, s.y), k1, k2, n, e) - p) * sign(s.y);
    u /= max(length(u), 1e-6); v /= max(length(v), 1e-6);
    vec3 N = cross(u, v); N /= max(length(N), 1e-5);
    pulse = exp(-pow((length(p) - wave * 1.9) * 4.5, 2.0)) * exp(-wave * 1.1);
    float thick = mix(0.30 / count, 0.022 + 0.030 * loud + 0.02 * kick, e);
    p += N * (VERTEX.z * thick + e * (0.10 * pulse + 0.05 * loud));
    vec3 o = normalize(u * NORMAL.x + v * NORMAL.y + N * NORMAL.z);
    p *= 1.0 + 0.05 * kick;
    at = mat3(stance) * p; out_ = mat3(stance) * o;
    place = m; wall = 1.0 - abs(NORMAL.z); pane = 1.0 - abs(VERTEX.z); back = NORMAL.z < -0.5 ? 1.0 : 0.0;
    POSITION = VIEWPROJECTION_MATRIX * vec4(at, 1.0);
    if (n > count - 0.5) POSITION = vec4(0.0, 0.0, -2.0, 1.0);
}
