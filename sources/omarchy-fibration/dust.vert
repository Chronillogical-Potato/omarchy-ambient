VARYING vec2 spot;
VARYING vec3 sparkCol;
VARYING float sparkLight;
VARYING float sparkCrest;

const float TAU = 6.28318530718;
const float PI = 3.14159265359;
const float INV_LOOP = 1.0 / 6283.185307179586;

uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash1(float n) { return float(scramble(uint(n + 23.0) * 0x85ebca77u) >> 8) / 16777216.0; }

vec3 deepCol(vec3 c, float isL) {
    float hi = max(c.r, max(c.g, c.b));
    float lo = min(c.r, min(c.g, c.b));
    float sat = hi - lo;
    float k = smoothstep(0.02, 0.18, sat);
    vec3 vivid = max(c - lo * 0.78 * k, 0.0) * mix(1.0, 1.2, k);
    return mix(vivid, mix(c * 0.80, vivid * 0.70, k * 0.82), isL);
}

vec3 huePick(int i, vec3 cR, vec3 cM, vec3 cB, vec3 cC, vec3 cG, vec3 cY) {
    return i < 3 ? (i == 0 ? cR : i == 1 ? cM : cB) : i == 3 ? cC : i == 4 ? cG : i == 5 ? cY : cR;
}

vec3 hueOf(float n, float isL, vec3 cR, vec3 cM, vec3 cB, vec3 cC, vec3 cG, vec3 cY) {
    float t = mod(n, 6.0);
    int i = int(t);
    return deepCol(mix(huePick(i, cR, cM, cB, cC, cG, cY), huePick(i + 1, cR, cM, cB, cC, cG, cY), smoothstep(0.0, 1.0, t - float(i))), isL);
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
    vec4 q = rot4Dust * vec4(st * cos(phi + psi), st * sin(phi + psi), ct * sin(psi), ct * cos(psi));
    q.w *= 0.72;
    vec3 center = q.xyz * ((5.45 + h1 * 0.9) / (1.0 - q.w));
    float maxR = 13.8;
    center *= maxR / sqrt(dot(center, center) + maxR * maxR * 0.68);

    float m = 1.0, crest = 0.0;
    if (shifting > 0.5) {
        float field = dot(normalize(center + vec3(0.0, 0.001, 0.0)), normalize(vec3(0.58, 0.68, 0.45))) * 0.52
                    + q.w * 0.35;
        float front = mix(-1.25, 1.25, smoothstep(0.0, 1.0, shiftP));
        m = smoothstep(front + 0.16, front - 0.16, field);
        float x = (field - front) / 0.12;
        crest = exp(-x * x) * sin(clamp(shiftP, 0.0, 1.0) * PI);
    }

    float h = hash1(id * 4.31);
    vec3 colA = hueOf(aSeed * 6.0 + h * 6.0, aLight, aR.rgb, aM.rgb, aB.rgb, aC.rgb, aG.rgb, aY.rgb);
    if (shifting > 0.5) {
        vec3 colB = hueOf(bSeed * 6.0 + h * 6.0, bLight, bR.rgb, bM.rgb, bB.rgb, bC.rgb, bG.rgb, bY.rgb);
        sparkCol = mix(colB, colA, m);
    } else {
        sparkCol = colA;
    }
    sparkLight = mix(bLight, aLight, m);
    sparkCrest = crest;

    vec3 viewZ = normalize(CAMERA_POSITION - center);
    vec3 viewX = normalize(cross(vec3(0.0, 1.0, 0.0), viewZ));
    vec3 viewY = cross(viewZ, viewX);

    float sz = (0.055 + 0.085 * h2) * (1.0 + 0.6 * kick + 0.8 * crest);
    vec3 pos = center + (viewX * VERTEX.x + viewY * VERTEX.y) * (sz * 0.02);
    spot = UV0 * 2.0 - 1.0;
    POSITION = VIEWPROJECTION_MATRIX * vec4(pos, 1.0);
}
