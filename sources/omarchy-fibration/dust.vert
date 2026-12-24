VARYING vec2 spot;
VARYING float sparkId;
VARYING float shiftMix;
VARYING float shiftCrest;

const float TAU = 6.28318530718;
const float PI = 3.14159265359;
const float INV_LOOP = 1.0 / 6283.185307179586;

uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash1(float n) { return float(scramble(uint(n + 23.0) * 0x85ebca77u) >> 8) / 16777216.0; }

vec4 rot2(vec4 p, float a, int i, int j) {
    float c = cos(a), s = sin(a);
    float u = p[i], v = p[j];
    p[i] = u * c - v * s;
    p[j] = u * s + v * c;
    return p;
}

void MAIN()
{
    float id = float(INSTANCE_INDEX);
    float h1 = hash1(id * 1.13);
    float h2 = hash1(id * 3.71 + 5.0);
    float h3 = hash1(id * 7.29 + 11.0);

    float theta = mix(1.05, 2.08, h1);
    float phi = h2 * TAU;
    float speed = (1.0 + floor(h3 * 3.0)) * 32.0 * INV_LOOP;
    float psi = (h3 + flow * speed) * TAU;

    float ct = cos(theta * 0.5), st = sin(theta * 0.5);
    vec4 q = vec4(st * cos(phi + psi), st * sin(phi + psi), ct * sin(psi), ct * cos(psi));
    q = rot2(q, turn4.x * 0.65 + sin(time * 0.043) * 0.26, 0, 3);
    q = rot2(q, turn4.y * 0.60 + sin(time * 0.057 + 1.2) * 0.22, 1, 3);
    q = rot2(q, 0.28 + sin(time * 0.037) * 0.20, 1, 2);
    q = rot2(q, turn4.w * 0.85, 0, 1);
    q.w *= 0.72;
    vec3 center = q.xyz / (1.0 - q.w) * (5.45 + h1 * 0.9);
    float r = length(center);
    float maxR = 13.8;
    center *= (maxR * r / sqrt(r * r + maxR * maxR * 0.68)) / max(r, 1e-4);

    float field = dot(normalize(center + vec3(0.0, 0.001, 0.0)), normalize(vec3(0.58, 0.68, 0.45))) * 0.52
                + q.w * 0.35;
    float front = mix(-1.25, 1.25, smoothstep(0.0, 1.0, shiftP));
    shiftMix = smoothstep(front + 0.16, front - 0.16, field);
    float inShift = step(0.001, shiftP) * step(shiftP, 0.999);
    shiftCrest = exp(-pow((field - front) / 0.12, 2.0)) * sin(clamp(shiftP, 0.0, 1.0) * PI) * inShift;

    vec3 viewZ = normalize(CAMERA_POSITION - center);
    vec3 viewX = normalize(cross(vec3(0.0, 1.0, 0.0), viewZ));
    vec3 viewY = cross(viewZ, viewX);

    float sz = (0.055 + 0.085 * h2) * (1.0 + 0.6 * kick + 0.8 * shiftCrest);
    vec3 pos = center + (viewX * VERTEX.x + viewY * VERTEX.y) * (sz * 0.02);
    spot = UV0 * 2.0 - 1.0;
    sparkId = id;
    POSITION = VIEWPROJECTION_MATRIX * vec4(pos, 1.0);
}
