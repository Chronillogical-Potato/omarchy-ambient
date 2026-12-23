VARYING vec3 own;
VARYING vec3 face;
VARYING float far;
VARYING vec3 world_;

float hash(float n) { return fract(sin(n * 12.9898 + 1.7) * 43758.5453); }

// Shared by all that touches the water: where a point of the calm sea is now.
// `wave` is the great wave: where its crest is, how tall, and which way it
// breaks. k comes back as how high up the wave the point is.
vec3 sea(vec2 a, out float k, out float tall)
{
    vec3 p = vec3(a.x, 0.0, a.y);
    vec2 d1 = vec2(0.92, 0.39), d2 = vec2(-0.55, 0.83), d3 = vec2(0.99, -0.12);
    float f1 = dot(a, d1) * 0.115 + time * 0.95, f2 = dot(a, d2) * 0.19 + time * 1.2, f3 = dot(a, d3) * 0.06 - time * 0.55;
    p.y = (sin(f1) * 1.15 + sin(f2) * 0.6 + sin(f3) * 1.5) * swell;
    p.xz += (d1 * cos(f1) * 1.5 + d2 * cos(f2) * 0.8) * swell;
    float s = (a.x - wave.x) * wave.z + 0.0035 * (a.y - 8.0) * (a.y - 8.0);
    tall = wave.y * smoothstep(58.0, 30.0, a.y) * smoothstep(-62.0, -6.0, a.y) * (0.94 + 0.06 * sin(a.y * 0.35 + time));
    // Long back, steep front.
    float w = s > 0.0 ? 12.0 : 25.0;
    k = exp(-s * s / (w * w));
    float lip = exp(-(s - 4.5) * (s - 4.5) / 14.0);
    p.x += wave.z * tall * (0.62 * smoothstep(0.35, 1.0, k) + 0.30 * lip);
    p.y += tall * (k - 0.27 * lip);
    return p;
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
    float i = float(INSTANCE_INDEX);
    vec2 a = vec2(hash(i) * 150.0 - 75.0, 42.0 - 120.0 * hash(i + 0.4));
    a.x += sin(time * 0.05 + i) * 9.0;
    // Not through the gate's posts.
    a.x += 9.0 * exp(-abs(a.y + 14.0) * 0.2);
    float k, tall;
    vec3 at = sea(a, k, tall), e = sea(a + vec2(0.6, 0.0), k, tall), n = sea(a + vec2(0.0, 0.6), k, tall);
    vec3 x = normalize(e - at), z = normalize(n - at), y = normalize(cross(z, x));
    float turn = hash(i + 0.8) * 6.28 + time * floor(100.0 * (hash(i + 0.9) - 0.5) + 0.5) * 0.001, c = cos(turn), s = sin(turn);
    own = VERTEX * 0.02;
    vec3 q = own * vec3(1.45, 1.9, 1.45) * (1.0 - 0.12 * own.y);
    q = vec3(c * q.x + s * q.z, q.y + 1.5, c * q.z - s * q.x);
    face = NORMAL;
    q.y += heard(hash(i + 0.55)) * 3.4;
    // The big wave takes the ones in its way under.
    float gone = smoothstep(0.35, 0.7, k) * smoothstep(5.0, 12.0, tall);
    world_ = at + (x * q.x + y * q.y + z * q.z) * (1.0 - gone);
    far = length(world_ - CAMERA_POSITION);
    POSITION = VIEWPROJECTION_MATRIX * vec4(world_, 1.0);
}
