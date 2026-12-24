VARYING vec2 spot;
VARYING float sparkId;
VARYING float shiftMix;
VARYING float shiftCrest;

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

vec3 hueOf(float n, float isL, vec3 cR, vec3 cM, vec3 cB, vec3 cC, vec3 cG, vec3 cY) {
    float t = mod(n, 6.0);
    int i = int(t);
    vec3 all[7] = vec3[7](cR, cM, cB, cC, cG, cY, cR);
    return deepCol(mix(all[i], all[i + 1], smoothstep(0.0, 1.0, t - float(i))), isL);
}

void MAIN()
{
    float r = length(spot);
    if (r > 1.0) discard;
    float id = floor(sparkId + 0.5);
    float h = hash1(id * 4.31);
    float glow = exp(-r * r * 5.2);
    float isL = mix(bLight, aLight, shiftMix);
    vec3 colB = hueOf(bSeed * 6.0 + h * 6.0, bLight, bR.rgb, bM.rgb, bB.rgb, bC.rgb, bG.rgb, bY.rgb);
    vec3 colA = hueOf(aSeed * 6.0 + h * 6.0, aLight, aR.rgb, aM.rgb, aB.rgb, aC.rgb, aG.rgb, aY.rgb);
    vec3 col = mix(colB, colA, shiftMix);
    col = mix(col, vec3(1.0), glow * 0.55 * (1.0 - isL));
    float alpha = glow * mix(0.75, 0.48, isL) * (0.7 + 0.5 * bass + shiftCrest);
    FRAGCOLOR = vec4(col * alpha, alpha);
}
