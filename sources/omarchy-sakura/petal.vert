VARYING vec2 spot;
VARYING vec4 tone;

// Shared by all of the scene: the wind, and the mirror. With flip the same
// models are drawn upside down, as the water shows them.
vec3 sway(vec3 p, float flex)
{
    float g = 0.45 + wind * 1.5;
    float slow = sin(time * 0.8 + p.x * 0.05) + 0.5 * sin(time * 1.7 + p.z * 0.11);
    p.x += (slow * 0.55 + wind * 1.4) * flex * flex * 2.4 * g + sin(time * 3.1 + p.y + p.x) * 0.10 * flex * g;
    p.y += sin(time * 1.3 + p.x * 0.12) * 0.40 * flex * flex * g;
    return p;
}
vec3 mirrored(vec3 p)
{
    if (flip < 0.5) return p;
    p.x += sin(p.y * 1.6 + time * 1.5) * (0.12 + 0.016 * p.y) + sin(p.y * 0.55 - time * 0.9 + p.z) * 0.25;
    return vec3(p.x, -p.y, p.z);
}

float hash(float n) { return fract(sin(n * 12.9898 + 1.7) * 43758.5453); }

// The strokes of the mark: x, y, width, height in cells, y down.
const vec4 STROKES[13] = vec4[13](vec4(0, 0, 15, 1), vec4(0, 1, 1, 14), vec4(14, 1, 1, 14), vec4(1, 14, 7, 1), vec4(9, 14, 5, 1),
    vec4(7, 1, 1, 2), vec4(2, 2, 5, 1), vec4(11, 2, 2, 1), vec4(2, 3, 1, 10), vec4(12, 3, 1, 10), vec4(1, 7, 1, 1), vec4(3, 12, 9, 1), vec4(7, 13, 1, 1));

vec2 inMark(float pick, float a, float b)
{
    // Even over the strokes' area, 95 cells in all.
    float left = pick * 95.0;
    for (int s = 0; s < 13; ++s) {
        float area = STROKES[s].z * STROKES[s].w;
        if (left < area) return vec2(STROKES[s].x + a * STROKES[s].z - 7.5, 7.5 - STROKES[s].y - b * STROKES[s].w);
        left -= area;
    }
    return vec2(0.0);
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
    float i = float(INSTANCE_INDEX), a = hash(i), b = hash(i + 0.31), c = hash(i + 0.67), e = hash(i + 0.93);
    // Falling: out of the crown, down the wind and onto the water.
    float turnsInLap = floor((0.045 + 0.04 * e) * 6283.1853 + 0.5), turns = b * 7.0 + time * turnsInLap / 6283.1853, t = fract(turns), lap = mod(floor(turns), turnsInLap);
    float u = hash(i + lap * 0.17) * 6.2832, r = sqrt(hash(i + lap * 0.29 + 0.5)) * 27.0;
    vec3 start = vec3(cos(u) * r * 1.1 + 2.0, 20.0 + 22.0 * c * (1.0 - r * r / 1100.0), sin(u) * r * 0.8);
    float fall = t * 46.0;
    vec3 at = start + vec3(fall * (0.35 + 0.5 * a) + blown * t * 1.2, -fall, sin(u * 3.0) * fall * 0.15);
    at.x += sin(time * 1.3 + i) * 1.6 + sin(time * 0.7 + i * 1.7) * 1.2;
    at.z += cos(time * 1.1 + i * 2.0) * 1.4;
    // Whoever points stirs them.
    vec3 off = at - eye, away = off - aim * max(dot(off, aim), 0.0);
    float d = length(away);
    vec3 out_ = away / max(d, 0.3);
    at += (out_ * 7.0 + cross(aim, out_) * 9.0) * exp(-d * d * 0.012) * hand;
    float life = smoothstep(0.0, 0.05, t) * step(0.15, at.y);

    // Drawing the mark in front of the moon.
    float g = smoothstep(e * 0.55, e * 0.55 + 0.45, gather);
    vec2 m = g > 0.0 ? inMark(a, b, c) : vec2(0.0);
    vec3 right0 = normalize(vec3(-moon.z, 0.0, moon.x));
    vec3 up0 = cross(right0, moon.xyz);
    vec3 home = center + (right0 * m.x + up0 * m.y) * cell;
    home += vec3(sin(time * 1.7 + i), cos(time * 1.4 + i * 1.3), sin(time * 1.1 + i)) * 0.14;
    // They get there in a whirl.
    float whirl = (1.0 - g) * 7.0 + i;
    vec3 way = mix(at, home, g) + (right0 * cos(whirl) + up0 * sin(whirl)) * 15.0 * g * (1.0 - g) * (0.4 + e);
    vec3 world = g > 0.0 ? way : at;
    life = mix(life, 1.0, g);

    float t1 = time * floor((1.3 + 1.6 * a) * 1000.0 + 0.5) * 0.001 + i, t2 = time * floor((0.8 + b) * 1000.0 + 0.5) * 0.001 + i * 1.7;
    vec3 right = normalize(cross(CAMERA_DIRECTION, vec3(0.0, 1.0, 0.0))), up = cross(right, CAMERA_DIRECTION);
    spot = VERTEX.xy * 0.02;
    vec2 q = vec2(cos(t2) * spot.x - sin(t2) * spot.y, sin(t2) * spot.x + cos(t2) * spot.y);
    q.y *= 0.35 + 0.65 * abs(cos(t1));
    float size = mix(0.36 + 0.32 * e, cell * 0.42 * (1.0 + heard((m.x + 7.5) / 15.0) * 0.55), g) * life * smoothstep(3.0, 12.0, distance(world, eye));
    tone = vec4(e, g, cos(t1), a);
    POSITION = VIEWPROJECTION_MATRIX * vec4(mirrored(world + (right * q.x + up * q.y) * size), 1.0);
}
