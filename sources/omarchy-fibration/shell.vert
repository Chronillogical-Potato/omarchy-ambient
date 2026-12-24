VARYING vec2 uv;
VARYING vec3 worldPos;
VARYING vec3 nrm;
VARYING float shellIdx;
VARYING float shiftMix;
VARYING float shiftCrest;

const float TAU = 6.28318530718;
const float PI = 3.14159265359;

vec4 rot2(vec4 p, float a, int i, int j) {
    float c = cos(a), s = sin(a);
    float u = p[i], v = p[j];
    p[i] = u * c - v * s;
    p[j] = u * s + v * c;
    return p;
}

vec3 torusPt(float u, float v, float theta, float tiltBias, out float wOut) {
    float phi = u * TAU;
    float psi = v * TAU + flow * 0.22;
    float halfT = theta * 0.5;
    float ct = cos(halfT), st = sin(halfT);
    vec4 q = vec4(st * cos(phi + psi), st * sin(phi + psi), ct * sin(psi), ct * cos(psi));

    q = rot2(q, turn4.x * 0.65 + sin(time * 0.043 + tiltBias) * 0.26, 0, 3);
    q = rot2(q, turn4.y * 0.60 + sin(time * 0.057 + 1.2) * 0.22, 1, 3);
    q = rot2(q, 0.28 + sin(time * 0.037) * 0.20, 1, 2);
    q = rot2(q, turn4.w * 0.85, 0, 1);

    q.w *= 0.72 - 0.08 * sin(pulse * 2.0) * exp(-pulse * 0.9);
    wOut = q.w;
    vec3 p = q.xyz / (1.0 - q.w) * (5.35 + 0.30 * bass);
    float r = length(p);
    float maxR = 13.8;
    p *= (maxR * r / sqrt(r * r + maxR * maxR * 0.68)) / max(r, 1e-4);
    return p;
}

void MAIN()
{
    float idx = float(INSTANCE_INDEX);
    float u = UV0.x;
    float v = UV0.y;
    float theta = mix(1.12, 1.98, idx / 2.0);
    float tilt = mix(bSeed, aSeed, 0.5) * TAU;

    float wHere;
    vec3 p = torusPt(u, v, theta, tilt, wHere);
    vec3 pu = torusPt(u + 0.008, v, theta, tilt, wHere);
    vec3 pv = torusPt(u, v + 0.008, theta, tilt, wHere);
    nrm = normalize(cross(pu - p, pv - p) + vec3(0.0001, 0.0, 0.0));
    worldPos = p;
    uv = vec2(u, v);
    shellIdx = idx;

    float field = dot(normalize(p + vec3(0.0, 0.001, 0.0)), normalize(vec3(0.58, 0.68, 0.45))) * 0.52
                + wHere * 0.35
                + (length(p) / 14.0 - 0.5) * 0.22;
    float front = mix(-1.25, 1.25, smoothstep(0.0, 1.0, shiftP));
    shiftMix = smoothstep(front + 0.16, front - 0.16, field);
    float inShift = step(0.001, shiftP) * step(shiftP, 0.999);
    shiftCrest = exp(-pow((field - front) / 0.12, 2.0)) * sin(clamp(shiftP, 0.0, 1.0) * PI) * inShift;

    POSITION = VIEWPROJECTION_MATRIX * vec4(p, 1.0);
}
