VARYING vec2 spot;
VARYING vec3 world;
VARYING vec4 trait;
VARYING float loud;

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

// How loud the music is at t, from its lowest band (0) to its highest (1).
float heard(float t)
{
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i / 4][i % 4], spectrum[j / 4][j % 4], b - float(i));
}

void MAIN()
{
    float id = UV1.x, flex = UV1.y;
    // Each one opens in its own time, and a gust takes some of them.
    float open = smoothstep(id * 0.7, id * 0.7 + 0.3, bloom) * (1.0 - smoothstep(0.0, 0.12, bare - fract(id * 7.31)));
    vec3 n = normalize(NORMAL + 0.25 * vec3(sin(time * 2.0 + id * 40.0), cos(time * 1.6 + id * 60.0), 0.0) * (0.4 + wind));
    vec3 a = normalize(cross(n, vec3(0.13, 1.0, 0.07))), b = cross(n, a);
    float turn = id * 50.0, c = cos(turn), s = sin(turn);
    vec2 q = vec2(c * UV0.x - s * UV0.y, s * UV0.x + c * UV0.y);
    float size = (0.62 + 0.34 * fract(id * 13.7)) * open * thick;
    loud = heard(fract(id * 3.7));
    size *= 1.0 + loud * 0.45;
    world = sway(VERTEX, flex) * vec3(place.w, abs(place.w), abs(place.w)) + place.xyz + (a * q.x + b * q.y) * size;
    spot = UV0;
    trait = vec4(id, dot(n, moon.xyz), clamp((VERTEX.y - 14.0) / 30.0, 0.0, 1.0), dot(n, normalize(vec3(-0.4, 0.6, 0.7))));
    POSITION = VIEWPROJECTION_MATRIX * vec4(mirrored(world), 1.0);
}
