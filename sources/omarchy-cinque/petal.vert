VARYING vec2 spot;
VARYING vec4 tone;
VARYING vec3 world;

// Whole numbers all the way: with sines two neighbours may not agree on a corner.
uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash(float n) { return float(scramble(uint(int(floor(n * 256.0 + 0.5))) + 0x9e3779b9u) >> 8) / 16777216.0; }
float hash2(vec2 p) { ivec2 i = ivec2(floor(p * 64.0 + 0.5)); return float(scramble(uint(i.x) + scramble(uint(i.y) + 0x3c6ef372u)) >> 8) / 16777216.0; }
float noise(vec2 p)
{
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash2(i), hash2(i + vec2(1, 0)), f.x), mix(hash2(i + vec2(0, 1)), hash2(i + vec2(1, 1)), f.x), f.y);
}

void MAIN()
{
    // Row 0: where it left the tree and when. Row 1: its first push and how long
    // it falls. Row 2: where it comes to lie.
    vec4 from = texelFetch(fall, ivec2(INSTANCE_INDEX, 0), 0), push = texelFetch(fall, ivec2(INSTANCE_INDEX, 1), 0), bed = texelFetch(fall, ivec2(INSTANCE_INDEX, 2), 0);
    float i = float(INSTANCE_INDEX), a = hash(i), b = hash(i + 0.31), age = time - from.w, t = clamp(age / max(push.w, 0.01), 0.0, 1.0);
    float slow = 1.0 - exp(-2.0 * age), end = 1.0 - exp(-2.0 * push.w);
    // The push dies in the air; the rest is wind and its own weight.
    vec3 coast = push.xyz * 0.5;
    vec3 at = from.xyz + coast * slow + (bed.xyz - from.xyz - coast * end) * t;
    float loose = smoothstep(0.0, 0.12, t) * smoothstep(1.0, 0.86, t);
    at += vec3(sin(time * (1.7 + a) + i), 0.35 * sin(time * 2.3 + i * 1.9), cos(time * (1.3 + b) + i * 1.7)) * 0.16 * loose;
    float spin = step(t, 0.999) * age;
    float t1 = spin * (2.0 + 2.5 * a) + i, t2 = spin * (1.2 + 1.8 * b) + i * 1.7;
    vec3 axis = normalize(vec3(sin(t2) * loose, 1.0, cos(t1) * loose) + vec3(hash(i + 3.0) - 0.5, 0.0, hash(i + 5.0) - 0.5) * 0.35);
    vec3 right = normalize(cross(axis, vec3(sin(i), 0.1, cos(i)))), up = cross(right, axis);
    // Falling they face the eye half of the time.
    vec3 eyeR = normalize(cross(CAMERA_DIRECTION, vec3(0.0, 1.0, 0.0))), eyeU = cross(eyeR, CAMERA_DIRECTION);
    float c = cos(t1), s = sin(t1);
    right = normalize(mix(right, eyeR * c + eyeU * s, 0.75 * loose)); up = normalize(mix(up, (eyeU * c - eyeR * s) * (0.35 + 0.65 * abs(cos(t2))), 0.75 * loose));
    spot = VERTEX.xy * 0.02;
    float size = (0.034 + 0.022 * b) * step(0.0, age) * smoothstep(bed.w, bed.w - 3.0, age) * smoothstep(0.25, 0.9, distance(at, CAMERA_POSITION));
    world = at + (right * spot.x + up * spot.y) * size;
    tone = vec4(a, b, axis.y, 0.0);
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
