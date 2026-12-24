VARYING vec3 world;
VARYING vec3 aside;   // across the thread, as wide as it is
VARYING vec3 body;    // side or corner, and whether it is a joint
VARYING vec4 own;     // where it is on the sphere before it turns
VARYING float mark_;  // its number, and how far along
VARYING vec4 seen;
uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash(float n) { return float(scramble(uint(int(floor(n + 0.5))) + 0x3c6ef372u) >> 8) / 16777216.0; }
// How loud the music is at t, from its lowest band (0) to its highest (1).
float heard(float t)
{
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i / 4][i % 4], spectrum[j / 4][j % 4], b - float(i));
}
// Nothing takes more than its share of the picture, however near it comes.
float slim(float wide, float far) { float x = wide / (far * 0.050); return wide / sqrt(1.0 + x * x); }
void MAIN()
{
    own = vec4(VERTEX, UV0.x); mark_ = UV1.y;
    vec4 p = turn * own;
    float open = 1.0 / (1.0008 - p.w), t = fract(UV1.y), wide = width * 100.0 * open;
    world = p.xyz * open * 100.0;
    float gone = smoothstep(26.0, 80.0, distance(world, CAMERA_POSITION)) * smoothstep(26.0, 14.0, open);
    vec3 look = CAMERA_POSITION - world;
    if (UV1.y < 0.0) {
        float loud = heard(hash(mark_));
        vec3 right = normalize(cross(vec3(0.0, 1.0, 0.0), look)), up = normalize(cross(look, right));
        wide *= (style > 0.5 && style < 1.5 ? 2.6 : style > 2.5 ? 1.5 : 2.0) * (1.0 + 0.45 * loud + 0.12 * kick) * gone; wide = slim(wide, length(look) * 1.5);
        aside = right; body = vec3(NORMAL.xy, 1.0);
        world += (right * NORMAL.x + up * NORMAL.y) * wide;
    } else {
        vec4 r = turn * vec4(NORMAL, UV0.y);
        vec3 along = normalize(r.xyz + p.xyz * open * r.w);
        // Each kind has a profile of its own: even, a bone, a braid, a string of beads.
        float shape = style < 0.5 ? 1.0 : style < 1.5 ? 0.45 + 2.0 * pow(abs(t - 0.5) * 2.0, 3.0) : style < 2.5 ? 1.5 : 1.0;
        wide *= shape * gone * (1.0 + 0.10 * kick); wide = slim(wide, length(look));
        vec3 s = cross(along, look); s /= max(length(s), 1e-3);
        aside = s; body = vec3(UV1.x, 0.0, 0.0);
        world += s * UV1.x * wide;
    }
    seen = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
    POSITION = seen;
    seen.y *= NDC_Y_UP;
}
