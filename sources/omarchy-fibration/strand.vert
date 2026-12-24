VARYING vec2 strandUv;
VARYING vec3 worldPos;
VARYING vec3 viewNormal;
VARYING vec3 baseCol;
VARYING vec3 accCol;
VARYING vec3 inkCol;
VARYING vec4 vData;   // x: flowPhase, y: fiberPhi, z: loud, w: depthFade * fadeOut
VARYING vec3 vFx;     // x: shiftCrest, y: waveHit, z: isL

const float TAU = 6.28318530718;
const float PI = 3.14159265359;
const float INV_LOOP = 1.0 / 6283.185307179586;

float heard(float t) {
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i >> 2][i & 3], spectrum[j >> 2][j & 3], b - float(i));
}

uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash1(float n) { return float(scramble(uint(n + 11.0) * 0x9e3779b1u) >> 8) / 16777216.0; }

vec3 deepCol(vec3 c, float isL) {
    float hi = max(c.r, max(c.g, c.b));
    float lo = min(c.r, min(c.g, c.b));
    float sat = hi - lo;
    float k = smoothstep(0.02, 0.18, sat);
    vec3 vivid = max(c - lo * 0.80 * k, 0.0) * mix(1.0, 1.28, k);
    return mix(vivid, mix(c * 0.78, vivid * 0.72, k * 0.82), isL);
}

vec3 huePick(int i, vec3 cR, vec3 cM, vec3 cB, vec3 cC, vec3 cG, vec3 cY) {
    return i < 3 ? (i == 0 ? cR : i == 1 ? cM : cB) : i == 3 ? cC : i == 4 ? cG : i == 5 ? cY : cR;
}

vec3 hueOf(float n, float isL, vec3 cR, vec3 cM, vec3 cB, vec3 cC, vec3 cG, vec3 cY) {
    float t = mod(n, 6.0);
    int i = int(t);
    vec3 c0 = huePick(i, cR, cM, cB, cC, cG, cY);
    vec3 c1 = huePick(i + 1, cR, cM, cB, cC, cG, cY);
    return deepCol(mix(c0, c1, smoothstep(0.0, 1.0, t - float(i))), isL);
}

// Four distinct, airy, unmistakable Hopf foliations selected per theme seed.
void baseAngles(float id, float total, float seed, out float theta, out float phi, out float layer) {
    float mode = floor(min(seed, 0.9999) * 4.0);
    float u = id / max(total, 1.0);
    float h = hash1(id * 1.37 + 3.0);

    if (mode < 0.5) {
        // 0: Nested Crown Tori: 4 distinct airy Clifford torus rings
        float ring = floor(u * 4.0);
        float inRing = fract(u * 4.0);
        layer = ring / 3.0;
        theta = mix(1.08, 2.02, layer);
        phi = inRing * TAU + ring * 0.42 + seed * TAU;
    } else if (mode < 1.5) {
        // 1: Lotus Rosette: 5-lobed flower modulation sculpting sweeping Hopf petals
        float petals = 4.0 + floor(fract(seed * 5.7) * 3.0);
        float ring = floor(u * 3.0);
        float inRing = fract(u * 3.0);
        phi = inRing * TAU + ring * 0.35;
        float petal = 0.5 + 0.5 * cos(phi * petals + ring * 0.9);
        layer = ring / 2.0 * 0.65 + petal * 0.35;
        theta = mix(1.12, 2.10, (ring / 2.0) * 0.55 + petal * 0.45);
    } else if (mode < 2.5) {
        // 2: Cathedral Braids: spaced clusters forming sculpted luminous arches
        float clusters = 6.0;
        float cIdx = floor(u * clusters);
        float inC = fract(u * clusters);
        float ring = floor(inC * 2.0);
        float pos = fract(inC * 2.0);
        phi = (cIdx / clusters) * TAU + (pos - 0.5) * 0.62 + seed * TAU;
        theta = mix(1.18, 1.98, ring) + (pos - 0.5) * 0.14;
        layer = fract((cIdx + ring * 0.5) / clusters);
    } else {
        // 3: Dual Vortex Halo: inner vertical ring + wide tilted equatorial crown
        float split = step(0.45, u);
        float s = split < 0.5 ? u / 0.45 : (u - 0.45) / 0.55;
        layer = mix(0.20, 0.85, split);
        theta = mix(1.02 + 0.22 * fract(s * 2.0), 1.72 + 0.36 * fract(s * 2.0), split);
        phi = fract(s * 2.0) * TAU + split * 0.85;
    }
    theta += (h - 0.5) * 0.025;
}

// Smooth Hopf projection with zero hard clamping or kinks. scene.qml works out the turn in
// 4D (rotM), so gentle that tori breathe inside out without ever collapsing into a ball, and
// the breath in W of audio and clicks (wScale).
vec3 hopfPoint(float theta, float phi, float psi, mat4 rotM, float scale, out float wOut) {
    float halfT = theta * 0.5;
    float ct = cos(halfT), st = sin(halfT);
    float ap = phi + psi;
    // Align the main torus aperture cleanly facing the camera (+z axis is the central hole)
    vec4 q = rotM * vec4(st * cos(ap), st * sin(ap), ct * sin(psi), ct * cos(psi));
    q.w *= wScale;
    wOut = q.w;
    // Pure stereographic projection (never singular because |q.w| <= 0.80), softened
    // radially so that wide soaring arches stay inside a graceful frame
    vec3 p = q.xyz * (scale / (1.0 - q.w));
    float r2 = dot(p, p);
    float maxR = 13.8;
    p *= maxR / sqrt(r2 + maxR * maxR * 0.68);
    return p;
}

// The same, and which way the circle runs there.
vec3 hopfWithTangent(float theta, float phi, float psi, mat4 rotM, float scale, out float wOut, out vec3 tangent) {
    float halfT = theta * 0.5;
    float ct = cos(halfT), st = sin(halfT);
    float ap = phi + psi;
    float cap = cos(ap), sap = sin(ap);
    float cpsi = cos(psi), spsi = sin(psi);
    vec4 q = rotM * vec4(st * cap, st * sap, ct * spsi, ct * cpsi);
    vec4 dq = rotM * vec4(-st * sap, st * cap, ct * cpsi, -ct * spsi);
    q.w *= wScale;
    dq.w *= wScale;
    wOut = q.w;
    float invW = 1.0 / (1.0 - q.w);
    vec3 u = q.xyz * invW;
    vec3 du = (dq.xyz + u * dq.w) * invW;
    float maxR = 13.8;
    float c2 = maxR * maxR * 0.68;
    float s2 = scale * scale;
    float d2 = dot(u, u) * s2 + c2;
    vec3 dp = du - u * (dot(u, du) * s2 / d2);
    tangent = normalize(dp + vec3(0.0001, 0.0, 0.0));
    return u * (scale * maxR / sqrt(d2));
}

void MAIN()
{
    float id = float(INSTANCE_INDEX);
    float across = UV0.x;
    float s = UV0.y;
    float psi = s * TAU + flow * 0.22;

    float tA, pA, lA;
    baseAngles(id, totalCount, aSeed, tA, pA, lA);
    float bandIdx = fract(lA * 0.85 + hash1(id * 2.13) * 0.15);
    float loud = heard(bandIdx);

    float theta = tA, phi = pA, layer = lA;
    float m = 1.0, crest = 0.0, d0;
    mat4 rotM = rot4A;
    vec3 p0, tangent;
    float wHere;

    // Between two themes a fiber is on its way from one foliation to the other.
    if (shifting > 0.5) {
        float tB, pB, lB;
        baseAngles(id, totalCount, bSeed, tB, pB, lB);
        float wB, wA;
        vec3 posB = hopfPoint(tB, pB, psi, rot4B, 5.35 + 0.45 * loud, wB);
        vec3 posA = hopfPoint(tA, pA, psi, rot4A, 5.35 + 0.45 * loud, wA);
        vec3 midP = mix(posB, posA, 0.5);
        d0 = length(midP);
        float field = dot(midP / max(d0, 1e-4), normalize(vec3(0.58, 0.68, 0.45))) * 0.52
                    + mix(wB, wA, 0.5) * 0.35
                    + (d0 / 14.0 - 0.5) * 0.22;
        float front = mix(-1.25, 1.25, smoothstep(0.0, 1.0, shiftP));
        m = smoothstep(front + 0.16, front - 0.16, field);
        float x = (field - front) / 0.12;
        crest = exp(-x * x) * sin(clamp(shiftP, 0.0, 1.0) * PI);
        theta = mix(tB, tA, m);
        phi = mix(pB, pA, m);
        layer = mix(lB, lA, m);
        rotM = rot4B * (1.0 - m) + rot4A * m;
    } else {
        float wTmp;
        vec3 posA = hopfPoint(tA, pA, psi, rot4A, 5.35 + 0.45 * loud, wTmp);
        d0 = length(posA);
    }

    float wDist = d0 - pulse * 9.5;
    float waveP = exp(-wDist * wDist * 0.14) * waveDecay;
    float scale = 5.35 + 0.45 * loud + 0.42 * waveP;
    p0 = hopfWithTangent(theta, phi, psi, rotM, scale, wHere, tangent);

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

    float fiberPhi = fract(phi / TAU);
    float h = hash1(id * 3.17 + 7.0);
    float flowPhase = flow * (float(48.0 + floor(h * 4.0) * 16.0) * INV_LOOP) * 6.0;
    float p1Phase = (h - flowPhase) * TAU;
    float p2Phase = (fiberPhi + flowPhase * 0.5) * TAU;
    // Gently keep strands from cluttering directly in front of the central Omarchy mark
    float centerGap = smoothstep(1.35, 3.35, length(p0.xy)) + step(p0.z, 0.5);
    float fadeOut = smoothstep(2.5, 5.5, dist) * mix(0.28, 1.0, clamp(centerGap, 0.0, 1.0));
    float depthFade = 0.50 + 0.50 * smoothstep(-0.85, 0.65, wHere);

    // Sweep the FULL theme hue circle around the torus AND across nested shells!
    vec3 colA = hueOf(aSeed * 6.0 + fiberPhi * 6.0 + layer * 1.45, aLight, aR.rgb, aM.rgb, aB.rgb, aC.rgb, aG.rgb, aY.rgb);
    if (shifting > 0.5) {
        vec3 colB = hueOf(bSeed * 6.0 + fiberPhi * 6.0 + layer * 1.45, bLight, bR.rgb, bM.rgb, bB.rgb, bC.rgb, bG.rgb, bY.rgb);
        baseCol = mix(colB, colA, m);
        accCol = mix(deepCol(bAcc.rgb, bLight), deepCol(aAcc.rgb, aLight), m);
        inkCol = mix(bInk.rgb, aInk.rgb, m);
    } else {
        baseCol = colA;
        accCol = deepCol(aAcc.rgb, aLight);
        inkCol = aInk.rgb;
    }

    vData = vec4(p1Phase, p2Phase, loud, fadeOut * depthFade);
    vFx = vec3(crest, waveP, mix(bLight, aLight, m));
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
