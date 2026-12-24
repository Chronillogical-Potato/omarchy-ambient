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
VARYING vec3 own;       // its color, that across the circle, and that of its cut edges
VARYING vec3 across;
VARYING vec3 next;

float heard(float t)
{
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i / 4][i % 4], spectrum[j / 4][j % 4], b - float(i));
}
// The theme's colors in a circle, as deep as they go.
vec3 deep_(vec3 c) { float low = min(c.r, min(c.g, c.b)), high = max(c.r, max(c.g, c.b)); return mix(max(c - low * 0.80, 0.0) * high / max(high - low * 0.80, 0.05), c * 0.96, light * 0.35); }
vec3 raw(int n) { return n < 3 ? (n == 0 ? hueR.rgb : n == 1 ? hueY.rgb : hueG.rgb) : n == 3 ? hueC.rgb : n == 4 ? hueB.rgb : n == 5 ? hueM.rgb : hueR.rgb; }
vec3 hue_(float n) { n = mod(n + first, 6.0); int i = int(n); return deep_(mix(raw(i), raw(i + 1), smoothstep(0.3, 0.7, n - float(i)))); }
vec2 mul(vec2 a, vec2 b) { return vec2(a.x * b.x - a.y * b.y, a.x * b.y + a.y * b.x); }
vec2 div_(vec2 a, vec2 b) { return vec2(a.x * b.x + a.y * b.y, a.y * b.x - a.x * b.y) / max(dot(b, b), 1e-8); }
// z to the power 2/n, in the k-th of its n branches.
vec2 root(vec2 z, float k)
{
    float r = pow(max(length(z), 1e-5), 2.0 / degree), a = (atan(z.y, z.x) * 2.0 + 6.2831853 * k) / degree;
    return r * vec2(cos(a), sin(a));
}
// Turned in four dimensions; `lean` has the cosine and sine of both angles.
vec4 turned(vec4 q) { q.zw = vec2(lean.x * q.z - lean.y * q.w, lean.y * q.z + lean.x * q.w); q.xw = vec2(lean.z * q.x - lean.w * q.w, lean.w * q.x + lean.z * q.w); return q; }
// One of the n * n sheets of z1^n + z2^n = 1, which has four dimensions, turned in them
// and seen from three; and how it runs with m.x and m.y.
vec3 curled(vec2 m, float k1, float k2, out vec3 u, out vec3 v)
{
    float x = m.x, y = (m.y * 0.5 + 0.5) * 1.5707963, ch = cosh(x), sh = sinh(x), c = cos(y), s = sin(y);
    vec2 z1 = vec2(ch * c, sh * s), z2 = vec2(ch * s, -sh * c), a = root(z1, k1), b = root(z2, k2);
    vec2 da = div_(a, z1) * 2.0 / degree, db = div_(b, z2) * 2.0 / degree;
    vec2 ax = mul(da, vec2(sh * c, ch * s)), ay = mul(da, vec2(-ch * s, sh * c)) * 0.78539816, bx = mul(db, vec2(sh * s, -ch * c)), by = mul(db, z1) * 0.78539816;
    vec4 q = turned(vec4(a.x, b.x, a.y, b.y)), qx = turned(vec4(ax.x, bx.x, ax.y, bx.y)), qy = turned(vec4(ay.x, by.x, ay.y, by.y));
    float near = 1.0 + 0.22 * q.w; u = qx.xyz * near + q.xyz * 0.22 * qx.w; v = qy.xyz * near + q.xyz * 0.22 * qy.w;
    return q.xyz * near;
}

void MAIN()
{
    float n = float(INSTANCE_INDEX), k1 = floor(n / degree + 0.001), k2 = n - k1 * degree, count = degree * degree, layer = (n + 0.5) / count - 0.5;
    vec2 m = VERTEX.xy; which = k1 + k2 * 2.0;
    loud = heard(fract(n * 0.381966));
    // One after another they leave.
    float e = clamp(fold * 1.55 - 0.55 * n / count, 0.0, 1.0); e = e * e * e * (e * (e * 6.0 - 15.0) + 10.0); open_ = e;
    // On its way it swells, so that no two cross as sheets of paper would.
    float swell = 1.0 + 0.16 * sin(e * 3.1415926); vec3 p = vec3(m * 1.36, -layer * 0.72 * (1.0 + 0.35 * bass)), u = vec3(1.0, 0.0, 0.0), v = vec3(0.0, 1.0, 0.0);
    if (e > 0.0) {
        vec3 cu, cv, c = curled(m, k1, k2, cu, cv);
        // Where one of the two is 0 there is no slope: that of a step to the side.
        if (abs(m.x) < 0.01 && abs(m.y) > 0.99) curled(vec2(0.012, m.y * 0.988), k1, k2, cu, cv);
        p = mix(p, c * big, e) * swell; u = mix(u * 1.36, cu * big, e); v = mix(v * 1.36, cv * big, e);
        u /= max(length(u), 1e-6); v /= max(length(v), 1e-6);
    }
    vec3 N = cross(u, v); N /= max(length(N), 1e-5);
    pulse = (length(p) - wave * 1.9) * 4.5; pulse = exp(-pulse * pulse - wave * 1.1);
    float thick = mix(0.30 / count, 0.022 + 0.030 * loud + 0.02 * kick, e);
    p += N * (VERTEX.z * thick + e * (0.10 * pulse + 0.05 * loud));
    vec3 o = normalize(u * NORMAL.x + v * NORMAL.y + N * NORMAL.z);
    p *= 1.0 + 0.05 * kick;
    at = mat3(stance) * p; out_ = mat3(stance) * o;
    place = m; wall = 1.0 - abs(NORMAL.z); pane = 1.0 - abs(VERTEX.z); back = NORMAL.z < -0.5 ? 1.0 : 0.0;
    own = hue_(which + back * 2.0); across = hue_(which + 3.0); next = hue_(which + 1.0);
    POSITION = VIEWPROJECTION_MATRIX * vec4(at, 1.0);
}
