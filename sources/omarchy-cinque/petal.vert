VARYING vec2 spot;
VARYING vec4 tone;
VARYING vec3 world;

// Whole numbers all the way: with sines two neighbours may not agree on a corner.
uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash(float n) { return float(scramble(uint(int(floor(n * 256.0 + 0.5))) + 0x9e3779b9u) >> 8) / 16777216.0; }

void MAIN()
{
    // Row 0: where it left the tree and when. Row 1: its first push and how long
    // it falls. Row 2: where it comes to lie.
    vec4 from = texelFetch(fall, ivec2(INSTANCE_INDEX, 0), 0), bed = texelFetch(fall, ivec2(INSTANCE_INDEX, 2), 0);
    float age = time - from.w;
    if (age <= 0.0 || age >= bed.w) {
        spot = vec2(0.0);
        tone = vec4(0.0);
        world = vec3(0.0);
        POSITION = vec4(2.0, 2.0, 2.0, 1.0);
        return;
    }
    vec4 push = texelFetch(fall, ivec2(INSTANCE_INDEX, 1), 0);
    float i = float(INSTANCE_INDEX), a = hash(i), b = hash(i + 0.31), t = clamp(age / max(push.w, 0.01), 0.0, 1.0);
    float slow = 1.0 - exp(-2.0 * age), end = 1.0 - exp(-2.0 * push.w);
    // The push dies in the air; the rest is wind and its own weight.
    vec3 coast = push.xyz * 0.5;
    vec3 at = from.xyz + coast * slow + (bed.xyz - from.xyz - coast * end) * t;
    float loose = smoothstep(0.0, 0.12, t) * smoothstep(1.0, 0.86, t);
    at += vec3(sin(time * floor((1.7 + a) * 1000.0 + 0.5) * 0.001 + i), 0.35 * sin(time * 2.3 + i * 1.9), cos(time * floor((1.3 + b) * 1000.0 + 0.5) * 0.001 + i * 1.7)) * 0.16 * loose;
    float size = (0.034 + 0.022 * b) * smoothstep(bed.w, bed.w - 3.0, age) * smoothstep(0.25, 0.9, distance(at, CAMERA_POSITION));
    if (size <= 0.0) {
        spot = vec2(0.0);
        tone = vec4(0.0);
        world = vec3(0.0);
        POSITION = vec4(2.0, 2.0, 2.0, 1.0);
        return;
    }
    float spin = step(t, 0.999) * age;
    float t1 = spin * (2.0 + 2.5 * a) + i, t2 = spin * (1.2 + 1.8 * b) + i * 1.7;
    vec3 axis = normalize(vec3(sin(t2) * loose, 1.0, cos(t1) * loose) + vec3(hash(i + 3.0) - 0.5, 0.0, hash(i + 5.0) - 0.5) * 0.35);
    vec3 right = normalize(cross(axis, vec3(sin(i), 0.1, cos(i)))), up = cross(right, axis);
    // Falling they face the eye half of the time.
    vec3 eyeR = normalize(cross(CAMERA_DIRECTION, vec3(0.0, 1.0, 0.0))), eyeU = cross(eyeR, CAMERA_DIRECTION);
    float c = cos(t1), s = sin(t1);
    right = normalize(mix(right, eyeR * c + eyeU * s, 0.75 * loose)); up = normalize(mix(up, (eyeU * c - eyeR * s) * (0.35 + 0.65 * abs(cos(t2))), 0.75 * loose));
    spot = VERTEX.xy * 0.02;
    world = at + (right * spot.x + up * spot.y) * size;
    tone = vec4(a, b, axis.y, 0.0);
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
