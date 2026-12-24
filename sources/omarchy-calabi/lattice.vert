VARYING vec3 worldPos;
VARYING vec3 worldNrm;
VARYING float cellHue;
VARYING float shiftMix;
VARYING float shiftCrest;
VARYING vec4 seen;

const float TAU = 6.28318530718;
const float PI = 3.14159265359;
const float INV_LOOP = 1.0 / 6283.185307179586;

uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash1(float n) { return float(scramble(uint(n + 7.0) * 0x9e3779b1u) >> 8) / 16777216.0; }

// Sleek twisted Calabi-Yau ribbon torus knot (architectural rings receding in mist)
vec3 miniShape(float u, float v, float lobes, float spin) {
    float a = u * TAU;
    float b = v * TAU;
    float twist = lobes * a * 0.5 + spin;
    float R = 0.88 + 0.16 * cos(lobes * a);
    float rx = 0.22 + 0.08 * cos(b * 2.0);
    float ry = 0.14 + 0.06 * sin(b * 2.0);
    float cb = cos(b + twist), sb = sin(b + twist);
    float rad = R + rx * cb;
    return vec3(rad * cos(a), ry * sb + 0.12 * sin(lobes * a), rad * sin(a));
}

void MAIN()
{
    float id = float(INSTANCE_INDEX);
    float cols = 16.0;
    float gx = mod(id, cols) - (cols - 1.0) * 0.5;
    float gz = floor(id / cols);

    float h = hash1(id * 1.91);
    float spacing = 7.4;
    float rows = 18.0;
    float zWrap = mod(gz * spacing + flow * (24.0 * spacing * INV_LOOP), rows * spacing) - rows * spacing * 0.65;
    vec3 center = vec3(gx * spacing + (mod(gz, 2.0) - 0.5) * spacing * 0.48,
                       -8.0 + sin(time * 0.17 + id * 0.7) * 0.45 + 0.30 * bass * h,
                       zWrap - 8.0);

    float dHero = length(center.xz);
    center.y -= exp(-dHero * dHero * 0.015) * 3.0;

    float lobesB = 3.0 + floor(min(bSeed, 0.9999) * 5.0);
    float lobesA = 3.0 + floor(min(aSeed, 0.9999) * 5.0);

    float field = dot(normalize(center + vec3(0.0, 0.001, 0.0)), normalize(vec3(-0.62, 0.56, 0.55))) * 0.60;
    float front = mix(-1.2, 1.2, smoothstep(0.0, 1.0, shiftP));
    shiftMix = smoothstep(front + 0.14, front - 0.14, field);
    float inShift = step(0.001, shiftP) * step(shiftP, 0.999);
    shiftCrest = exp(-pow((field - front) / 0.10, 2.0)) * sin(clamp(shiftP, 0.0, 1.0) * PI) * inShift;

    float lobes = mix(lobesB, lobesA, shiftMix);
    float spin = time * (0.25 + 0.18 * h) + h * TAU;
    float size = (1.15 + 0.52 * h) * (1.0 + 0.14 * kick * h + 0.22 * shiftCrest);

    vec3 local = miniShape(UV0.x, UV0.y, lobes, spin) * size;
    vec3 lu = miniShape(UV0.x + 0.025, UV0.y, lobes, spin) * size;
    vec3 lv = miniShape(UV0.x, UV0.y + 0.025, lobes, spin) * size;
    float ct = cos(0.35 + h * 0.4), st = sin(0.35 + h * 0.4);
    local = vec3(local.x, local.y * ct - local.z * st, local.y * st + local.z * ct);
    lu = vec3(lu.x, lu.y * ct - lu.z * st, lu.y * st + lu.z * ct);
    lv = vec3(lv.x, lv.y * ct - lv.z * st, lv.y * st + lv.z * ct);

    vec3 cr = cross(lu - local, lv - local);
    float clen = length(cr);
    worldNrm = clen > 1e-5 ? cr / clen : vec3(0.0, 1.0, 0.0);

    worldPos = center + local;
    cellHue = fract(h + id * 0.037);
    POSITION = VIEWPROJECTION_MATRIX * vec4(worldPos, 1.0);
    seen = POSITION;
}
