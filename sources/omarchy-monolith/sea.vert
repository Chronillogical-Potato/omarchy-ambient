VARYING vec3 world;
VARYING vec3 face;
VARYING vec3 tilt;
VARYING float lift;

const float PITCH = 9.0;

float ring(vec4 r, vec2 p)
{
    float age = time - r.z;
    if (age < 0.0 || age > 7.0) return 0.0;
    float d = distance(p, r.xy) - age * 190.0;
    return r.w * exp(-d * d * 0.0011) * cos(d * 0.055) * exp(-age * 0.55) * 34.0;
}

// How loud the music is at t, from its lowest band (0) to its highest (1).
float heard(float t)
{
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i / 4][i % 4], spectrum[j / 4][j % 4], b - float(i));
}

float height(vec2 p)
{
    float rough = 1.0 + storm * 1.8;
    float h = sin(p.x * 0.021 + time * 0.9) * 4.0 + sin(p.y * 0.026 - time * 0.7 + p.x * 0.008) * 4.0;
    h += sin((p.x + p.y) * 0.053 + time * 1.5) * 1.7 * rough + sin((p.x * 0.7 - p.y) * 0.081 - time * 1.9) * 1.1 * rough;
    float t = distance(p, touch.xz);
    h += touching * (exp(-t * t * 0.00042) * 26.0 + cos(t * 0.09 - time * 5.0) * exp(-t * 0.014) * 4.0);
    h += ring(ringA, p) + ring(ringB, p) + ring(ringC, p);
    // The music, lowest in the middle, rising behind the mark.
    h += heard(abs(p.x) / 560.0) * mix(12.0, 100.0, smoothstep(80.0, -200.0, p.y)) * smoothstep(-420.0, -300.0, p.y);
    // Keeps a calm basin under the mark.
    return h * mix(0.55, 1.0, smoothstep(40.0, 190.0, length(p)));
}

void MAIN()
{
    // Nobody sees them from below.
    if (NORMAL.y < -0.5) {
        world = face = tilt = vec3(0.0);
        lift = 0.0;
        POSITION = vec4(2.0, 2.0, 2.0, 1.0);
        return;
    }
    int i = INSTANCE_INDEX;
    vec2 at = vec2(float(i % 170) - 84.5, 42.0 - float(i / 170)) * PITCH;
    float h = height(at);
    // Only the top leans with the wave.
    tilt = vec3(0.0, 2.0 * PITCH, 0.0);
    if (NORMAL.y > 0.5) tilt = vec3(height(at - vec2(PITCH, 0.0)) - height(at + vec2(PITCH, 0.0)), 2.0 * PITCH,
                height(at - vec2(0.0, PITCH)) - height(at + vec2(0.0, PITCH)));
    lift = h;
    face = NORMAL;
    // The top face sits at the wave; the pillar reaches down out of sight.
    vec3 v = vec3(at.x + VERTEX.x * 0.01 * PITCH * 0.93, h + (VERTEX.y * 0.01 - 0.5) * 70.0, at.y + VERTEX.z * 0.01 * PITCH * 0.93);
    world = v;
    POSITION = VIEWPROJECTION_MATRIX * vec4(v, 1.0);
}
