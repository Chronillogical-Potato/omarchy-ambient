VARYING vec3 worldPos;
VARYING vec3 worldNrm;
VARYING vec2 patchUv;
VARYING float patchId;
VARYING float wVal;
VARYING float shiftMix;
VARYING float shiftCrest;
VARYING float sheetAlive;
VARYING vec4 seen;

float heard(float t) {
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i / 4][i % 4], spectrum[j / 4][j % 4], b - float(i));
}

vec3 deepCol(vec3 c, float isL) {
    float hi = max(c.r, max(c.g, c.b));
    float lo = min(c.r, min(c.g, c.b));
    float sat = hi - lo;
    float k = smoothstep(0.02, 0.18, sat);
    vec3 vivid = max(c - lo * 0.78 * k, 0.0) * mix(1.0, 1.24, k);
    return mix(vivid, mix(c * 0.80, vivid * 0.72, k * 0.82), isL);
}

vec3 hueOf(float n, float isL, vec3 cR, vec3 cM, vec3 cB, vec3 cC, vec3 cG, vec3 cY) {
    float t = mod(n, 6.0);
    int i = int(t);
    vec3 all[7] = vec3[7](cR, cM, cB, cC, cG, cY, cR);
    return deepCol(mix(all[i], all[i + 1], smoothstep(0.0, 1.0, t - float(i))), isL);
}

void MAIN()
{
    if (sheetAlive < 0.06) discard;

    vec3 n = normalize(worldNrm);
    vec3 v = normalize(CAMERA_POSITION - worldPos);
    if (dot(n, v) < 0.0) n = -n;
    float ndv = clamp(dot(n, v), 0.0, 1.0);
    float fres = pow(max(1.0 - ndv, 0.0), 2.5);

    float isL = mix(bLight, aLight, shiftMix);
    float loud = heard(fract(patchId * 1.3 + patchUv.x * 0.3));

    // Thin-film iridescent phase shifting by view angle, patch index, and 4th dimension W
    float film = fract(ndv * 1.15 + patchId * 0.72 + wVal * 0.25 + patchUv.y * 0.32);
    vec3 iridB = hueOf(bSeed * 6.0 + film * 6.0, bLight, bR.rgb, bM.rgb, bB.rgb, bC.rgb, bG.rgb, bY.rgb);
    vec3 iridA = hueOf(aSeed * 6.0 + film * 6.0, aLight, aR.rgb, aM.rgb, aB.rgb, aC.rgb, aG.rgb, aY.rgb);
    vec3 irid = mix(iridB, iridA, shiftMix);

    vec3 tintB = hueOf(bSeed * 6.0 + patchId * 4.5 + 1.2, bLight, bR.rgb, bM.rgb, bB.rgb, bC.rgb, bG.rgb, bY.rgb);
    vec3 tintA = hueOf(aSeed * 6.0 + patchId * 4.5 + 1.2, aLight, aR.rgb, aM.rgb, aB.rgb, aC.rgb, aG.rgb, aY.rgb);
    vec3 tint = mix(tintB, tintA, shiftMix);

    vec3 acc = mix(deepCol(bAcc.rgb, bLight), deepCol(aAcc.rgb, aLight), shiftMix);
    vec3 ink = mix(bInk.rgb, aInk.rgb, shiftMix);
    vec3 sky = mix(bSky.rgb, aSky.rgb, shiftMix);

    // Three-point glossy studio lighting for blown pearl glass feel
    vec3 L1 = normalize(vec3(0.58, 0.74, 0.45));
    vec3 L2 = normalize(vec3(-0.72, 0.22, -0.55));
    vec3 L3 = normalize(vec3(0.15, -0.78, 0.60));
    float d1 = 0.32 + 0.68 * max(dot(n, L1), 0.0);
    float d2 = max(dot(n, L2), 0.0);
    float d3 = max(dot(n, L3), 0.0);
    float sp1 = pow(max(dot(reflect(-L1, n), v), 0.0), 34.0);
    float sp2 = pow(max(dot(reflect(-L2, n), v), 0.0), 16.0);

    // Delicate wispy contour filaments revealing curvature (never harsh graph-paper grid)
    vec2 g = patchUv * vec2(4.0, 3.0);
    vec2 fw = max(fwidth(g), vec2(0.004));
    vec2 lineDist = abs(fract(g - 0.5) - 0.5) / fw;
    float rib = 1.0 - smoothstep(0.0, 1.15, min(lineDist.x, lineDist.y));
    // Soft metallic seam bevel along outer patch edges
    float edge = 1.0 - smoothstep(0.0, 0.028, min(min(patchUv.x, 1.0 - patchUv.x), min(patchUv.y, 1.0 - patchUv.y)));

    // Dark theme: deep lustrous liquid pearl & dichroic glass with studio sheen
    vec3 darkCol = mix(tint * 0.28, irid, 0.42 + 0.48 * fres) * d1;
    darkCol += irid * d2 * 0.52 + acc * d3 * 0.28;
    darkCol += mix(irid, vec3(1.0), 0.62) * (fres * 0.85 + sp1 * 1.35 + sp2 * 0.55);
    darkCol += mix(acc, vec3(1.0), 0.45) * (rib * 0.09 + edge * 0.28) * (0.75 + 0.55 * loud + 0.45 * kick);

    // Light theme: richly pigmented glazed ceramic & deep ink sculptural folds
    vec3 lightCol = mix(tint * 0.86, irid * 0.82, 0.42 + 0.42 * fres);
    lightCol *= (0.58 + 0.46 * d1 + 0.16 * d2);
    lightCol = mix(lightCol, mix(ink, tint, 0.35), pow(max(1.0 - d1, 0.0), 1.8) * 0.38);
    lightCol += mix(irid, vec3(1.0), 0.42) * sp1 * 0.62 + tint * fres * 0.22;
    lightCol = mix(lightCol, mix(ink, acc, 0.28), clamp(rib * 0.20 + edge * 0.58, 0.0, 0.78));

    vec3 col = mix(darkCol, lightCol, isL);

    // Soft atmospheric perspective into themed sky dome
    vec2 q = seen.xy / max(seen.w, 1e-4) * 0.5 + 0.5;
    vec3 farSky = texture(picture, vec2(q.x, 1.0 - q.y)).rgb;
    farSky = farSky * farSky;
    float dist = length(CAMERA_POSITION - worldPos);
    col = mix(col, farSky, smoothstep(22.0, 62.0, dist) * 0.65);

    // Peeling ThemeShift iridescent front glow
    vec3 crestCol = mix(mix(deepCol(aAcc.rgb, aLight), deepCol(bAcc.rgb, bLight), 0.25),
                        vec3(1.0), 0.42 * (1.0 - aLight));
    col = mix(col, crestCol * mix(1.45, 1.02, aLight), clamp(shiftCrest * 0.90, 0.0, 0.95));

    FRAGCOLOR = vec4(col, 1.0);
}
