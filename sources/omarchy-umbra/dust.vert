VARYING vec2 spot;
VARYING vec2 trait;
uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash(vec2 p) { ivec2 i = ivec2(floor(p + 0.5)); return float(scramble(uint(i.x) + scramble(uint(i.y) + 0x3c6ef372u)) >> 8) / 16777216.0; }
uint at3(vec3 p) { ivec3 i = ivec3(floor(p + 0.5)); return scramble(uint(i.x) * 0x9e3779b1u + uint(i.y) * 0x85ebca77u + uint(i.z) * 0xc2b2ae3du + 0x3c6ef372u); }
vec3 three(uint h) { return vec3(float(h & 1023u), float((h >> 10) & 1023u), float((h >> 20) & 1023u)) / 1023.0; }
// How loud the music is at t, from its lowest band (0) to its highest (1).
float heard(float t)
{
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i / 4][i % 4], spectrum[j / 4][j % 4], b - float(i));
}
// Embers and dust that hang in the air; whoever flies goes through them.
void MAIN()
{
    float i = float(INSTANCE_INDEX), a = hash(vec2(i, 81.0)), b = hash(vec2(i, 82.0)), c = hash(vec2(i, 83.0)), d = hash(vec2(i, 84.0));
    float ahead = mod(a * 192.0 - stand, 192.0);
    vec3 p = vec3((b - 0.5) * 120.0, mix(-14.0, 48.0, c), -ahead);
    p += vec3(sin(time * 0.31 + i), sin(time * 0.23 + i * 1.7) * 1.5, cos(time * 0.27 + i * 2.3)) * 1.8;
    vec3 off = p - eyeAt; float away = distance(CAMERA_POSITION, p);
    // The wave throws them.
    float f = (length(off) - wave * 190.0) * 0.03;
    p += normalize(off) * exp(-f * f) * exp(-wave * 0.55) * 7.0;
    vec3 right = normalize(cross(CAMERA_DIRECTION, vec3(0.0, 1.0, 0.0))), up = cross(right, CAMERA_DIRECTION);
    spot = VERTEX.xy * 0.02;
    trait = vec2(d, smoothstep(2.0, 9.0, away) * smoothstep(190.0, 110.0, away) * (0.5 + 0.5 * sin(time * (0.5 + floor(b * 12.0) * 0.1) + i)));
    float size = mix(0.05, 0.20, d * d) + away * 0.0009;
    POSITION = VIEWPROJECTION_MATRIX * vec4(p + (right * spot.x + up * spot.y) * size * (1.0 + 0.8 * kick), 1.0);
}
