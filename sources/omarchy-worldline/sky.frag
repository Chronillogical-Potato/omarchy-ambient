VARYING vec3 dir;

uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash2(vec2 p) { ivec2 i = ivec2(floor(p + 0.5)); return float(scramble(uint(i.x) + scramble(uint(i.y) + 0x3c6ef372u)) >> 8) / 16777216.0; }
uint at3(vec3 p) { ivec3 i = ivec3(floor(p + 0.5)); return scramble(uint(i.x) * 0x9e3779b1u + uint(i.y) * 0x85ebca77u + uint(i.z) * 0xc2b2ae3du + 0x3c6ef372u); }
float noise3(vec3 p) {
    vec3 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float n000 = float(at3(i + vec3(0.0, 0.0, 0.0)) >> 8) / 16777216.0;
    float n100 = float(at3(i + vec3(1.0, 0.0, 0.0)) >> 8) / 16777216.0;
    float n010 = float(at3(i + vec3(0.0, 1.0, 0.0)) >> 8) / 16777216.0;
    float n110 = float(at3(i + vec3(1.0, 1.0, 0.0)) >> 8) / 16777216.0;
    float n001 = float(at3(i + vec3(0.0, 0.0, 1.0)) >> 8) / 16777216.0;
    float n101 = float(at3(i + vec3(1.0, 0.0, 1.0)) >> 8) / 16777216.0;
    float n011 = float(at3(i + vec3(0.0, 1.0, 1.0)) >> 8) / 16777216.0;
    float n111 = float(at3(i + vec3(1.0, 1.0, 1.0)) >> 8) / 16777216.0;
    return mix(
        mix(mix(n000, n100, f.x), mix(n010, n110, f.x), f.y),
        mix(mix(n001, n101, f.x), mix(n011, n111, f.x), f.y),
        f.z
    );
}
float fbm(vec3 p) { return noise3(p) * 0.55 + noise3(p * 2.1 + 1.3) * 0.30 + noise3(p * 4.3 + 2.7) * 0.15; }

vec3 deepCol(vec3 c, float isL) {
    float hi = max(c.r, max(c.g, c.b));
    float lo = min(c.r, min(c.g, c.b));
    float sat = hi - lo;
    float k = smoothstep(0.02, 0.18, sat);
    vec3 vivid = max(c - lo * 0.78 * k, 0.0) * mix(1.0, 1.24, k);
    return mix(vivid, mix(c * 0.88, vivid * 0.76, k * 0.74), isL);
}

vec3 hueOf(float n, float isL, vec3 cR, vec3 cM, vec3 cB, vec3 cC, vec3 cG, vec3 cY) {
    float t = mod(n, 6.0);
    int i = int(t);
    vec3 all[7] = vec3[7](cR, cM, cB, cC, cG, cY, cR);
    return deepCol(mix(all[i], all[i + 1], smoothstep(0.0, 1.0, t - float(i))), isL);
}

vec3 skyPalette(vec3 d, vec3 drift, float seed, float isL, vec3 sky, vec3 ink, vec3 acc,
                vec3 cR, vec3 cY, vec3 cG, vec3 cC, vec3 cB, vec3 cM) {
    float rot = seed * 6.0;
    float cloud = fbm(d * 1.7 + drift + vec3(seed * 6.0, 0.0, 0.0));
    float hor = exp(-abs(d.y + 0.06) * 5.0);

    vec3 h0 = hueOf(rot + 0.5, isL, cR, cM, cB, cC, cG, cY);
    vec3 h1 = hueOf(rot + 2.8, isL, cR, cM, cB, cC, cG, cY);
    vec3 h2 = hueOf(rot + 4.4, isL, cR, cM, cB, cC, cG, cY);
    vec3 ac = deepCol(acc, isL);

    vec3 grad = mix(mix(h0, h1, smoothstep(-0.6, 0.6, d.z)), h2, smoothstep(-0.3, 0.7, d.y) * 0.55);
    vec3 darkCol = sky * 0.16 + grad * (0.11 + 0.24 * cloud) + ac * hor * (0.30 + 0.14 * bass);

    vec3 paper = mix(sky, vec3(1.0), 0.06);
    vec3 wash = mix(paper, grad, 0.12 + 0.24 * cloud + 0.16 * hor);
    wash = mix(wash, mix(paper, ink, 0.06), smoothstep(0.42, 0.95, d.y) * 0.24);
    return mix(darkCol, wash, isL);
}

void MAIN() {
    vec3 d = normalize(dir);
    float a = time * 0.008;
    vec3 drift = vec3(sin(a), cos(a * 2.0) * 0.2, cos(a)) * 1.4;

    vec3 colB = skyPalette(d, drift, bSeed, bLight, bSky.rgb, bInk.rgb, bAcc.rgb,
                           bR.rgb, bY.rgb, bG.rgb, bC.rgb, bB.rgb, bM.rgb);
    vec3 colA = skyPalette(d, drift, aSeed, aLight, aSky.rgb, aInk.rgb, aAcc.rgb,
                           aR.rgb, aY.rgb, aG.rgb, aC.rgb, aB.rgb, aM.rgb);

    float inShift = step(0.001, shiftP) * step(shiftP, 0.999);
    float front = shiftP * 2.2 - 1.1;
    float m = inShift > 0.5 ? smoothstep(front + 0.15, front - 0.15, d.z) : 1.0;
    float crest = exp(-pow((d.z - front) / 0.12, 2.0)) * inShift;

    vec3 col = mix(colB, colA, m);
    vec3 rim = mix(deepCol(aAcc.rgb, aLight), vec3(1.0), 0.35 * (1.0 - aLight));
    col += rim * crest * mix(0.65, 0.30, aLight);

    float grain = (hash2(gl_FragCoord.xy) - 0.5) / 255.0;
    FRAGCOLOR = vec4(sqrt(clamp(col, 0.0, 1.0)) + grain, 1.0);
}
