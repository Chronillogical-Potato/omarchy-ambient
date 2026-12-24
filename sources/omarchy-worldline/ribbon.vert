VARYING vec3 worldPos;
VARYING vec3 worldNrm;
VARYING vec2 uv;
VARYING float rIdx;
VARYING float zWorld;
VARYING float shiftMix;
VARYING float sliceGlow;
VARYING vec4 seen;

const float TAU = 6.28318530718;

float heard(float t) {
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i / 4][i % 4], spectrum[j / 4][j % 4], b - float(i));
}

vec3 trackAt(float id, float z, float seed, float loud) {
    float mode = floor(min(seed, 0.9999) * 4.0);
    float side = mod(id, 2.0) * 2.0 - 1.0;
    float pair = floor(id * 0.5) / 7.0;
    float t = z * 0.17 + flow * 0.24;
    float ph = pair * TAU + seed * TAU;

    if (mode < 0.5) {
        // 0: Grand Cathedral Vaults — towering symmetrical ribs arcing around the Omarchy mark
        float r = 4.8 + pair * 6.6 + 0.45 * loud;
        float a = mix(0.18, 1.32, pair) + 0.14 * sin(t * 1.1 + ph);
        return vec3(side * r * cos(a * 0.52) * 1.18, 0.6 + r * sin(a) * 0.92, z);
    } else if (mode < 1.5) {
        // 1: Colossal Triple Helix Braid — dramatic coiling DNA ribbons filling the whole frame
        float branch = mod(id, 3.0) * (TAU / 3.0);
        float ring = floor(id / 3.0) / 5.0;
        float rad = 4.6 + ring * 5.2 + 0.45 * loud;
        float a = t * 1.35 + branch + ring * 0.35;
        return vec3(cos(a) * rad * 1.15, 3.4 + sin(a) * rad * 0.72, z);
    } else if (mode < 2.5) {
        // 2: Sculpted Trefoil Knotwork — bold sweeping figure-8 Lissajous braids
        float rad = 5.4 + pair * 5.0 + 0.4 * loud;
        float a = t * 1.05 + ph * 0.8 + side * 1.2;
        return vec3(sin(a) * rad * 1.22 + 1.6 * sin(a * 2.0),
                    3.6 + cos(a * 1.5) * (rad * 0.52) + 1.1 * cos(a * 3.0),
                    z);
    } else {
        // 3: Monumental Octagonal Colonnade — bold symmetrical fluted gallery beams
        float ang = (id / 16.0) * TAU + 0.196;
        float r = 6.2 + 3.2 * mod(id, 2.0) + 0.45 * loud;
        float twist = sin(t * 0.85) * 0.28;
        return vec3(cos(ang + twist) * r * 1.28, 3.4 + sin(ang + twist) * r * 0.64, z);
    }
}

void MAIN() {
    float id = float(INSTANCE_INDEX);
    float u = UV0.x;
    float v = UV0.y;
    float z = mix(-20.0, 20.0, v);
    float loud = heard(id / 15.0);

    float inShift = step(0.001, shiftP) * step(shiftP, 0.999);
    float m = inShift > 0.5 ? smoothstep(presentZ + 0.35, presentZ - 0.35, z) : 1.0;

    vec3 cB = trackAt(id, z, bSeed, loud);
    vec3 cA = trackAt(id, z, aSeed, loud);
    vec3 c = mix(cB, cA, m);

    vec3 nB = trackAt(id, z + 0.35, bSeed, loud);
    vec3 nA = trackAt(id, z + 0.35, aSeed, loud);
    vec3 tang = normalize(mix(nB - cB, nA - cA, m) + vec3(0.0, 0.0, 0.001));
    vec3 upRef = abs(tang.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
    vec3 right = normalize(cross(tang, upRef));
    vec3 up = normalize(cross(right, tang));

    float slice = exp(-pow((z - presentZ) / 0.55, 2.0));
    float echoW = exp(-pow((abs(z - presentZ) - echo * 9.0) / 0.9, 2.0)) * exp(-echo * 0.65);
    float ang = u * TAU;
    float rx = (0.28 + 0.11 * mod(id, 3.0)) * (1.0 + 0.22 * loud + 0.36 * slice + 0.26 * echoW);
    float ry = (0.54 + 0.16 * mod(id + 1.0, 3.0)) * (1.0 + 0.18 * loud + 0.36 * slice + 0.26 * echoW);

    vec3 offset = right * (cos(ang) * rx) + up * (sin(ang) * ry);
    worldPos = c + offset;
    worldNrm = normalize(offset + vec3(0.0, 0.001, 0.0));
    uv = vec2(u, v);
    rIdx = id;
    zWorld = z;
    shiftMix = m;
    sliceGlow = clamp(slice + echoW * 0.65, 0.0, 1.4);

    POSITION = VIEWPROJECTION_MATRIX * vec4(worldPos, 1.0);
    seen = POSITION;
}
