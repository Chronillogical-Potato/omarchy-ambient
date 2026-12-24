VARYING vec2 strandUv;
VARYING vec3 worldPos;
VARYING vec3 viewNormal;
VARYING float fiberIdx;
VARYING float fiberBand;
VARYING float fiberLayer;
VARYING float fiberPhi;
VARYING float wCoord;
VARYING float shiftMix;
VARYING float shiftCrest;
VARYING float waveHit;
VARYING float fadeOut;

const float TAU = 6.28318530718;
const float PI = 3.14159265359;

float heard(float t) {
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i / 4][i % 4], spectrum[j / 4][j % 4], b - float(i));
}

uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash1(float n) { return float(scramble(uint(n + 11.0) * 0x9e3779b1u) >> 8) / 16777216.0; }

// Four distinct, airy, unmistakable Hopf foliations selected per theme seed.
void baseAngles(float id, float total, float seed, out float theta, out float phi, out float layer) {
    float mode = floor(min(seed, 0.9999) * 4.0);
    float u = id / max(total, 1.0);
    float h = hash1(id * 1.37 + 3.0);

    if (mode < 0.5) {
        // 0: Nested Crown Tori — 4 distinct airy Clifford torus rings
        float ring = floor(u * 4.0);
        float inRing = fract(u * 4.0);
        layer = ring / 3.0;
        theta = mix(1.08, 2.02, layer);
        phi = inRing * TAU + ring * 0.42 + seed * TAU;
    } else if (mode < 1.5) {
        // 1: Lotus Rosette — 5-lobed flower modulation sculpting sweeping Hopf petals
        float petals = 4.0 + floor(fract(seed * 5.7) * 3.0);
        float ring = floor(u * 3.0);
        float inRing = fract(u * 3.0);
        phi = inRing * TAU + ring * 0.35;
        float petal = 0.5 + 0.5 * cos(phi * petals + ring * 0.9);
        layer = ring / 2.0 * 0.65 + petal * 0.35;
        theta = mix(1.12, 2.10, (ring / 2.0) * 0.55 + petal * 0.45);
    } else if (mode < 2.5) {
        // 2: Cathedral Braids — spaced clusters forming sculpted luminous arches
        float clusters = 6.0;
        float cIdx = floor(u * clusters);
        float inC = fract(u * clusters);
        float ring = floor(inC * 2.0);
        float pos = fract(inC * 2.0);
        phi = (cIdx / clusters) * TAU + (pos - 0.5) * 0.62 + seed * TAU;
        theta = mix(1.18, 1.98, ring) + (pos - 0.5) * 0.14;
        layer = fract((cIdx + ring * 0.5) / clusters);
    } else {
        // 3: Dual Vortex Halo — inner vertical ring + wide tilted equatorial crown
        float split = step(0.45, u);
        float s = split < 0.5 ? u / 0.45 : (u - 0.45) / 0.55;
        layer = mix(0.20, 0.85, split);
        theta = mix(1.02 + 0.22 * fract(s * 2.0), 1.72 + 0.36 * fract(s * 2.0), split);
        phi = fract(s * 2.0) * TAU + split * 0.85;
    }
    theta += (h - 0.5) * 0.025;
}

vec4 rot2(vec4 p, float a, int i, int j) {
    float c = cos(a), s = sin(a);
    float u = p[i], v = p[j];
    p[i] = u * c - v * s;
    p[j] = u * s + v * c;
    return p;
}

// Smooth C-infinity Hopf projection with zero hard clamping or kinks.
vec3 hopfProject(float theta, float phi, float psi, float wavePush, float bandLoud, float tiltBias, out float wOut) {
    float halfT = theta * 0.5;
    float ct = cos(halfT);
    float st = sin(halfT);
    // Align the main torus aperture cleanly facing the camera (+z axis is the central hole)
    vec4 q = vec4(
        st * cos(phi + psi),
        st * sin(phi + psi),
        ct * sin(psi),
        ct * cos(psi)
    );

    // Gentle 4D turn so tori breathe inside out smoothly without ever collapsing into a ball
    float aXW = turn4.x * 0.65 + sin(time * 0.043 + tiltBias) * 0.26;
    float aYW = turn4.y * 0.60 + sin(time * 0.057 + 1.2) * 0.22;
    float aXY = turn4.w * 0.85;
    float aYZ = 0.28 + sin(time * 0.037) * 0.20;

    q = rot2(q, aXW, 0, 3);
    q = rot2(q, aYW, 1, 3);
    q = rot2(q, aYZ, 1, 2);
    q = rot2(q, aXY, 0, 1);

    // Audio / click inversion breath in W
    q.w *= 0.72 - 0.08 * sin(pulse * 2.0) * exp(-pulse * 0.9);
    wOut = q.w;

    // Pure smooth stereographic projection (never singular because |q.w| <= 0.80)
    vec3 p = q.xyz / (1.0 - q.w);

    // C-infinity radial softening keeps wide soaring arches inside a graceful frame
    float scale = 5.35 + 0.45 * bandLoud + 0.42 * wavePush;
    p *= scale;
    float r = length(p);
    float maxR = 13.8;
    float softR = maxR * r / sqrt(r * r + maxR * maxR * 0.68);
    p *= softR / max(r, 1e-4);
    return p;
}

void MAIN()
{
    float id = float(INSTANCE_INDEX);
    float across = UV0.x;
    float s = UV0.y;
    float psi = s * TAU + flow * 0.22;

    float tB, pB, lB, tA, pA, lA;
    baseAngles(id, totalCount, bSeed, tB, pB, lB);
    baseAngles(id, totalCount, aSeed, tA, pA, lA);

    float bandIdx = fract(lA * 0.85 + hash1(id * 2.13) * 0.15);
    float loud = heard(bandIdx);

    float wB, wA;
    vec3 posB = hopfProject(tB, pB, psi, 0.0, loud, bSeed * TAU, wB);
    vec3 posA = hopfProject(tA, pA, psi, 0.0, loud, aSeed * TAU, wA);
    vec3 midP = mix(posB, posA, 0.5);

    float field = dot(normalize(midP + vec3(0.0, 0.001, 0.0)), normalize(vec3(0.58, 0.68, 0.45))) * 0.52
                + mix(wB, wA, 0.5) * 0.35
                + (length(midP) / 14.0 - 0.5) * 0.22;
    float front = mix(-1.25, 1.25, smoothstep(0.0, 1.0, shiftP));
    float m = smoothstep(front + 0.16, front - 0.16, field);
    float inShift = step(0.001, shiftP) * step(shiftP, 0.999);
    float crest = exp(-pow((field - front) / 0.12, 2.0)) * sin(clamp(shiftP, 0.0, 1.0) * PI) * inShift;

    float theta = mix(tB, tA, m);
    float phi = mix(pB, pA, m);
    float layer = mix(lB, lA, m);
    float tilt = mix(bSeed, aSeed, m) * TAU;

    float d0 = length(midP);
    float wDist = d0 - pulse * 9.5;
    float waveP = exp(-wDist * wDist * 0.14) * exp(-pulse * 0.65);

    float wHere;
    vec3 p0 = hopfProject(theta, phi, psi, waveP, loud, tilt, wHere);
    vec3 p1 = hopfProject(theta, phi, psi + 0.032, waveP, loud, tilt, wHere);
    vec3 tangent = normalize(p1 - p0 + vec3(0.0001, 0.0, 0.0));

    vec3 toCam = CAMERA_POSITION - p0;
    float dist = max(length(toCam), 0.1);
    vec3 viewDir = toCam / dist;
    vec3 side = cross(tangent, viewDir);
    float sideLen = length(side);
    side = sideLen > 0.001 ? side / sideLen : normalize(cross(tangent, vec3(0.0, 1.0, 0.0)));

    float baseW = mix(0.032, 0.068, hash1(id * 5.71)) * widthScale;
    baseW *= 1.0 + 0.42 * loud + 0.35 * kick + 0.65 * waveP + 0.60 * crest;
    baseW *= clamp(dist * 0.044, 0.85, 1.80);

    vec3 world = p0 + side * (across * baseW);
    worldPos = world;
    viewNormal = normalize(mix(viewDir, side, across * 0.72));
    strandUv = vec2(across, s);
    fiberIdx = id;
    fiberBand = bandIdx;
    fiberLayer = layer;
    fiberPhi = fract(phi / TAU);
    wCoord = wHere;
    shiftMix = m;
    shiftCrest = crest;
    waveHit = waveP;
    // Gently keep strands from cluttering directly in front of the central Omarchy mark
    float centerGap = smoothstep(1.35, 3.35, length(p0.xy)) + step(p0.z, 0.5);
    fadeOut = smoothstep(2.5, 5.5, dist) * mix(0.28, 1.0, clamp(centerGap, 0.0, 1.0));

    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
