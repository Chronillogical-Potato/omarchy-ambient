VARYING vec3 worldPos;
VARYING vec3 worldNrm;
VARYING vec2 patchUv;
VARYING float patchId;
VARYING float wVal;
VARYING float shiftMix;
VARYING float shiftCrest;
VARYING float sheetAlive;
VARYING vec4 seen;

const float TAU = 6.28318530718;
const float PI = 3.14159265359;

vec2 cpow(vec2 z, float p) {
    float r = max(length(z), 1e-4);
    float a = atan(z.y, z.x) * p;
    float rp = pow(r, p);
    return vec2(cos(a), sin(a)) * rp;
}

vec2 cmul(vec2 a, vec2 b) {
    return vec2(a.x * b.x - a.y * b.y, a.x * b.y + a.y * b.x);
}

// Compute Calabi-Yau point for patch (k1, k2) of degree n: z1^n + z2^n = 1.
vec3 cyPoint(float u, float v, float k1, float k2, float n, float alpha, float beta, float wave, out float wOut) {
    float x = mix(-1.0, 1.0, u);
    float y = mix(0.004, PI * 0.5 - 0.004, v);
    float ch = 0.5 * (exp(x) + exp(-x));
    float sh = 0.5 * (exp(x) - exp(-x));
    vec2 coshZ = vec2(ch * cos(y), sh * sin(y));
    vec2 mIsinhZ = vec2(ch * sin(y), -sh * cos(y)); // -i * sinh(x + i y)

    float inv = 2.0 / n;
    vec2 r1 = vec2(cos(TAU * k1 / n), sin(TAU * k1 / n));
    vec2 r2 = vec2(cos(TAU * k2 / n), sin(TAU * k2 / n));
    vec2 z1 = cmul(r1, cpow(coshZ, inv));
    vec2 z2 = cmul(r2, cpow(mIsinhZ, inv));

    // Gently breathe/ripple the curled-up dimensions with audio and click
    float breathe = 1.0 + 0.07 * bass + 0.08 * wave * sin(x * 5.0 - ripple * 4.5);
    z1 *= breathe;
    z2 *= breathe;

    // 4D rotation mixing z1.im and z2.im (classic Calabi-Yau projection twist)
    float cA = cos(alpha), sA = sin(alpha);
    float cB = cos(beta), sB = sin(beta);
    float X = z1.x;
    float Y = z2.x * cB - z1.y * sB;
    float Z = z1.y * cA + z2.y * sA;
    float W = -z1.y * sA + z2.y * cA;
    wOut = W;

    // Gentle slow 3D turn so every sculptural petal catches the light
    float yaw = turn4.z * 0.45;
    float cy = cos(yaw), sy = sin(yaw);
    vec3 p = vec3(X * cy + Z * sy, Y, -X * sy + Z * cy);
    // Subtle tilt so the flower reads grandly from the hero camera
    float persp = 1.0 / max(1.0 - 0.14 * W, 0.58);
    return p * (3.75 * persp);
}

void MAIN()
{
    float idx = float(INSTANCE_INDEX);
    float k1 = floor(idx / 7.0);
    float k2 = mod(idx, 7.0);

    // Each theme seed selects its own Calabi-Yau fold degree n in {3, 4, 5, 6, 7}!
    float nB = 3.0 + floor(min(bSeed, 0.9999) * 5.0);
    float nA = 3.0 + floor(min(aSeed, 0.9999) * 5.0);
    float aliveB = step(k1, nB - 0.5) * step(k2, nB - 0.5);
    float aliveA = step(k1, nA - 0.5) * step(k2, nA - 0.5);

    float u = UV0.x;
    float v = UV0.y;
    float alpha = turn4.x;
    float beta = turn4.y;
    float rWave = exp(-ripple * 0.65);

    float wB, wA;
    vec3 pB = cyPoint(u, v, mod(k1, nB), mod(k2, nB), nB, alpha + bSeed * 0.6, beta, rWave, wB);
    vec3 pA = cyPoint(u, v, mod(k1, nA), mod(k2, nA), nA, alpha + aSeed * 0.6, beta, rWave, wA);
    vec3 midP = mix(pB, pA, 0.5);

    // Peeling sheet transition front across 3D + 4D coordinates
    float field = dot(normalize(midP + vec3(0.0, 0.001, 0.0)), normalize(vec3(-0.62, 0.56, 0.55))) * 0.60
                + mix(wB, wA, 0.5) * 0.25;
    float front = mix(-1.2, 1.2, smoothstep(0.0, 1.0, shiftP));
    float m = smoothstep(front + 0.14, front - 0.14, field);
    float inShift = step(0.001, shiftP) * step(shiftP, 0.999);
    float crest = exp(-pow((field - front) / 0.10, 2.0)) * sin(clamp(shiftP, 0.0, 1.0) * PI) * inShift;

    // Peel extra/new sheets gracefully outward along their angle as the front crosses
    float alive = mix(aliveB, aliveA, m);
    float effN = mix(nB, nA, m);
    float wHere;
    vec3 p0 = mix(pB, pA, m);

    vec3 puB = cyPoint(u + 0.015, v, mod(k1, nB), mod(k2, nB), nB, alpha + bSeed * 0.6, beta, rWave, wHere);
    vec3 puA = cyPoint(u + 0.015, v, mod(k1, nA), mod(k2, nA), nA, alpha + aSeed * 0.6, beta, rWave, wHere);
    vec3 pvB = cyPoint(u, v + 0.015, mod(k1, nB), mod(k2, nB), nB, alpha + bSeed * 0.6, beta, rWave, wHere);
    vec3 pvA = cyPoint(u, v + 0.015, mod(k1, nA), mod(k2, nA), nA, alpha + aSeed * 0.6, beta, rWave, wHere);
    vec3 dpdu = mix(puB - pB, puA - pA, m);
    vec3 dpdv = mix(pvB - pB, pvA - pA, m);
    vec3 cr = cross(dpdu, dpdv);
    float clen = length(cr);
    worldNrm = clen > 1e-5 ? cr / clen : vec3(0.0, 1.0, 0.0);

    // Smooth peel lift right along the front
    p0 += worldNrm * (crest * 0.55);
    // Shrink inactive patches to center cleanly when n < 7
    float scaleAlive = smoothstep(0.02, 0.98, alive);
    p0 *= mix(0.0, 1.0, scaleAlive);

    worldPos = p0;
    patchUv = vec2(u, v);
    patchId = idx / max(effN * effN, 1.0);
    wVal = mix(wB, wA, m);
    shiftMix = m;
    shiftCrest = crest;
    sheetAlive = scaleAlive;

    POSITION = VIEWPROJECTION_MATRIX * vec4(p0, 1.0);
    seen = POSITION;
}
