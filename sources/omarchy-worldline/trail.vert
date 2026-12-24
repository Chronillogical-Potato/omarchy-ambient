VARYING vec3 at;
VARYING vec3 out_;
VARYING vec3 moment;   // how long ago, its number, how far along
VARYING vec2 place;
VARYING float face;
VARYING float inner;
VARYING float loud;
VARYING float beat;

const float TAU = 6.2831853;
// What was heard that long ago: how loud, and whether there was a beat.
float then(mat4 a, mat4 b, mat4 c, mat4 d, float i)
{
    int n = int(i), k = n / 16, m = n - k * 16;
    return k == 0 ? a[m / 4][m % 4] : k == 1 ? b[m / 4][m % 4] : k == 2 ? c[m / 4][m % 4] : d[m / 4][m % 4];
}
float past(mat4 a, mat4 b, mat4 c, mat4 d, float ago)
{
    float i = clamp(ago / span * 63.0 + late, 0.0, 62.99), n = floor(i), f = i - n; f = f * f * (3.0 - 2.0 * f);
    return mix(then(a, b, c, d, n), then(a, b, c, d, n + 1.0), f);
}
// Where the mark number n was, that long ago, if now it is at the origin of time.
vec3 way(float ago, float n)
{
    float t = flow - ago, a, r; vec3 p = vec3(0.0, 0.0, -ago * 2.2);
    // It goes wider the longer ago, so that the present is near the middle.
    float wide = 0.45 + 0.55 * smoothstep(0.0, 5.0, ago);
    if (dance < 0.5) {              // A great coil.
        a = t * 0.8; p.xy = vec2(cos(a) * 6.4, sin(a) * 4.0) * wide; p.z = -ago * 1.7;
    } else if (dance < 1.5) {       // Three, in a braid.
        a = t * 0.7 + n * TAU / 3.0; p.xy = vec2(sin(a) * 6.2, sin(a * 2.0) * 2.5) * wide; p.z = -ago * 2.0 + cos(a) * 1.8;
    } else if (dance < 2.5) {       // Loops, over and over, as an aeroplane's.
        a = t * 0.9; p.xy = vec2(sin(a * 0.5) * 7.0, sin(a) * 3.6) * wide; p.z = -ago * 1.5 + cos(a) * 3.0 * wide;
    } else if (dance < 3.5) {       // Five around one, in step.
        a = n * TAU / 5.0 + t * 0.25; r = n > 4.5 ? 0.0 : 3.6 + 0.7 * sin(t * 1.1); p.xy = vec2(cos(a) * r * 1.45, sin(a) * r) * (0.75 + 0.25 * wide);
        p.xy += vec2(sin(t * 0.4) - sin(flow * 0.4), cos(t * 0.3) - cos(flow * 0.3)) * vec2(3.6, 1.6); p.z = -ago * 2.6;
    } else {                        // Two that chase each other in an eight.
        a = t * 0.6 + n * 3.1415927; p.xy = vec2(sin(a) * 7.0, sin(a * 2.0) * 3.0) * wide; p.z = -ago * 1.7 + cos(a) * 2.4 - 1.0;
    }
    return p;
}
float roll_(float ago, float n)
{
    float t = flow - ago;
    return dance < 0.5 ? 0.35 * sin(t * 0.5) : dance < 1.5 ? 0.9 * sin(t * 0.4 + n) : dance < 2.5 ? 0.7 * sin(t * 0.35) : dance < 3.5 ? (n > 4.5 ? -1.0 : 1.0) * t * 0.5 : t * 0.4 * (n < 0.5 ? 1.0 : -1.0);
}

void MAIN()
{
    float n = float(INSTANCE_INDEX), z = VERTEX.z;
    // From where it has got to, to where it began.
    float ago = mix(from, to, z), size = dance < 0.5 ? 1.60 : dance < 1.5 ? 1.30 : dance < 2.5 ? 1.40 : dance < 3.5 ? (n > 4.5 ? 1.70 : 0.95) : 1.50;
    loud = past(loud0, loud1, loud2, loud3, ago); beat = past(beat0, beat1, beat2, beat3, ago);
    vec3 p = way(ago, n), q = way(ago + 0.02, n), T = normalize(p - q + vec3(0.0, 0.0, 1e-5));
    // Now, it looks at us more than where it goes.
    T = normalize(mix(T, vec3(0.0, 0.0, 1.0), 0.82 * exp(-ago * 0.9)));
    vec3 S = normalize(cross(vec3(0.0, 1.0, 0.0), T)); vec3 U = cross(T, S);
    float r = roll_(ago, n), c = cos(r), s = sin(r);
    vec3 X = S * c + U * s, Y = U * c - S * s;
    size *= (0.80 + 0.30 * loud + 0.13 * beat) * smoothstep(span * 1.02, span * 0.70, ago) * smoothstep(0.0, 0.15, to - from);
    float w = exp(-pow((ago - wave * 6.0) * 1.6, 2.0)) * exp(-wave * 0.6); size *= 1.0 + 0.22 * w; beat += w;
    p += (X * VERTEX.x + Y * VERTEX.y) * size + vec3(0.0, 0.0, away);
    at = p; out_ = normalize(X * NORMAL.x + Y * NORMAL.y + T * NORMAL.z);
    moment = vec3(ago, n, z); place = VERTEX.xy; face = abs(NORMAL.z);
    // Walls that look inwards, into the mark.
    inner = max(abs(VERTEX.x), abs(VERTEX.y)) < 0.99 ? 1.0 - face : 0.0;
    POSITION = VIEWPROJECTION_MATRIX * vec4(p, 1.0);
}
