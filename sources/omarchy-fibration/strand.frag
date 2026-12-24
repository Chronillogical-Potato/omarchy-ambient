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

const float INV_LOOP = 1.0 / 6283.185307179586;

float heard(float t) {
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i / 4][i % 4], spectrum[j / 4][j % 4], b - float(i));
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

vec3 hueOf(float n, float isL, vec3 cR, vec3 cM, vec3 cB, vec3 cC, vec3 cG, vec3 cY) {
    float t = mod(n, 6.0);
    int i = int(t);
    vec3 all[7] = vec3[7](cR, cM, cB, cC, cG, cY, cR);
    return deepCol(mix(all[i], all[i + 1], smoothstep(0.0, 1.0, t - float(i))), isL);
}

void MAIN()
{
    float id = floor(fiberIdx + 0.5);
    float across = abs(strandUv.x);
    float s = strandUv.y;
    float h = hash1(id * 3.17 + 7.0);
    float loud = heard(fiberBand);

    // Silky smooth glowing cross-section with soft feathered edges (zero aliasing)
    float edge = 1.0 - smoothstep(0.18, 1.0, across);
    float core = exp(-across * across * 8.5);
    float cyl = sqrt(max(1.0 - across * across, 0.0));

    // Seamless luminous beads of light flowing along each circle
    float flowPhase = flow * (float(48.0 + floor(h * 4.0) * 16.0) * INV_LOOP) * 6.0;
    float p1 = pow(0.5 + 0.5 * sin((s * 6.2831853 * 2.0) - flowPhase * 6.2831853 + h * 6.2831853), 6.0);
    float p2 = pow(0.5 + 0.5 * sin((s * 6.2831853) + flowPhase * 3.1415926 + fiberPhi * 6.2831853), 3.0);
    float travel = 0.42 + 1.05 * p1 * (0.75 + 0.9 * loud + 0.65 * kick) + 0.35 * p2;

    // Sweep the FULL theme hue circle around the torus AND across nested shells!
    float hueSpanB = bSeed * 6.0 + fiberPhi * 6.0 + fiberLayer * 1.45;
    float hueSpanA = aSeed * 6.0 + fiberPhi * 6.0 + fiberLayer * 1.45;
    vec3 colB = hueOf(hueSpanB, bLight, bR.rgb, bM.rgb, bB.rgb, bC.rgb, bG.rgb, bY.rgb);
    vec3 colA = hueOf(hueSpanA, aLight, aR.rgb, aM.rgb, aB.rgb, aC.rgb, aG.rgb, aY.rgb);
    vec3 baseCol = mix(colB, colA, shiftMix);
    vec3 accCol = mix(deepCol(bAcc.rgb, bLight), deepCol(aAcc.rgb, aLight), shiftMix);
    vec3 inkCol = mix(bInk.rgb, aInk.rgb, shiftMix);
    float isL = mix(bLight, aLight, shiftMix);

    vec3 v = normalize(CAMERA_POSITION - worldPos);
    vec3 n = normalize(viewNormal);
    vec3 L = normalize(vec3(0.45, 0.72, 0.55));
    float ndl = 0.48 + 0.52 * max(dot(n, L), 0.0);
    float spec = pow(max(dot(reflect(-L, n), v), 0.0), 12.0) * cyl;

    // Dark theme: luminous silky light ribbons (never opaque yarn!)
    vec3 litDark = baseCol * (0.58 + 0.60 * ndl) * travel;
    litDark += mix(baseCol, vec3(1.0), 0.44) * core * (0.30 + 0.72 * p1 + 0.48 * loud + 0.32 * kick);
    litDark += mix(accCol, vec3(1.0), 0.45) * spec * 0.42;
    litDark += mix(accCol, vec3(1.0), 0.35) * waveHit * 0.85;

    // Light theme: translucent jewel-toned watercolor silk & fine ink contours
    vec3 inkTone = mix(baseCol * 0.85, inkCol, 0.14);
    vec3 litLight = inkTone * (0.76 + 0.24 * ndl);
    litLight = mix(litLight, mix(baseCol, vec3(1.0), 0.42), core * (0.20 + 0.38 * p1 + 0.18 * loud));
    litLight = mix(litLight, accCol, clamp(waveHit * 0.55, 0.0, 0.6));

    vec3 col = mix(litDark, litLight, isL);

    // Chromatic non-clipped energy crest along the ThemeShift front
    vec3 crestCol = mix(mix(deepCol(bAcc.rgb, bLight), deepCol(aAcc.rgb, aLight), smoothstep(0.0, 1.0, shiftP)),
                        vec3(1.0), 0.22 * (1.0 - isL));
    col = mix(col, crestCol * mix(1.22, 0.94, isL), clamp(shiftCrest * 0.65, 0.0, 0.72));

    float depthFade = 0.50 + 0.50 * smoothstep(-0.85, 0.65, wCoord);
    float alphaDark = edge * (0.14 + 0.42 * core + 0.18 * p1) * depthFade;
    float alphaLight = edge * (0.18 + 0.40 * core + 0.14 * cyl) * depthFade;
    float alpha = clamp(mix(alphaDark, alphaLight, isL) * fadeOut * (1.0 + 0.35 * shiftCrest), 0.0, 0.78);

    FRAGCOLOR = vec4(col * alpha, alpha);
}
