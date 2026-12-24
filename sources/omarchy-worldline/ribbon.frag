VARYING vec3 worldPos;
VARYING vec3 worldNrm;
VARYING vec2 uv;
VARYING float rIdx;
VARYING float zWorld;
VARYING float shiftMix;
VARYING float sliceGlow;
VARYING vec4 seen;

vec3 deepCol(vec3 c, float isL) {
    float hi = max(c.r, max(c.g, c.b));
    float lo = min(c.r, min(c.g, c.b));
    float sat = hi - lo;
    float k = smoothstep(0.02, 0.18, sat);
    vec3 vivid = max(c - lo * 0.78 * k, 0.0) * mix(1.0, 1.24, k);
    return mix(vivid, mix(c * 0.82, vivid * 0.72, k * 0.82), isL);
}

vec3 hueOf(float n, float isL, vec3 cR, vec3 cM, vec3 cB, vec3 cC, vec3 cG, vec3 cY) {
    float t = mod(n, 6.0);
    int i = int(t);
    vec3 all[7] = vec3[7](cR, cM, cB, cC, cG, cY, cR);
    return deepCol(mix(all[i], all[i + 1], smoothstep(0.0, 1.0, t - float(i))), isL);
}

void MAIN() {
    float id = floor(rIdx + 0.5);
    vec3 n = normalize(worldNrm);
    vec3 v = normalize(CAMERA_POSITION - worldPos);
    if (dot(n, v) < 0.0) n = -n;
    float fres = pow(max(1.0 - max(dot(n, v), 0.0), 0.0), 2.6);

    float isL = mix(bLight, aLight, shiftMix);
    vec3 pastB = hueOf(bSeed * 6.0 + id * 0.42, bLight, bR.rgb, bM.rgb, bB.rgb, bC.rgb, bG.rgb, bY.rgb);
    vec3 pastA = hueOf(aSeed * 6.0 + id * 0.42, aLight, aR.rgb, aM.rgb, aB.rgb, aC.rgb, aG.rgb, aY.rgb);
    vec3 futB = hueOf(bSeed * 6.0 + id * 0.42 + 2.8, bLight, bR.rgb, bM.rgb, bB.rgb, bC.rgb, bG.rgb, bY.rgb);
    vec3 futA = hueOf(aSeed * 6.0 + id * 0.42 + 2.8, aLight, aR.rgb, aM.rgb, aB.rgb, aC.rgb, aG.rgb, aY.rgb);

    float isFuture = smoothstep(presentZ - 0.35, presentZ + 0.35, zWorld);
    vec3 baseCol = mix(mix(pastB, pastA, shiftMix), mix(futB, futA, shiftMix), isFuture);
    vec3 acc = mix(deepCol(bAcc.rgb, bLight), deepCol(aAcc.rgb, aLight), shiftMix);
    vec3 ink = mix(bInk.rgb, aInk.rgb, shiftMix);
    vec3 sky = mix(bSky.rgb, aSky.rgb, shiftMix);

    vec3 L = normalize(vec3(0.55, 0.78, 0.45));
    float ndl = 0.36 + 0.64 * max(dot(n, L), 0.0);
    float spec = pow(max(dot(reflect(-L, n), v), 0.0), 24.0);
    float strata = 1.0 - smoothstep(0.0, 0.14, abs(fract(zWorld * 0.75) - 0.5));

    vec3 darkCol = baseCol * (0.28 + 0.62 * ndl) + mix(baseCol, vec3(1.0), 0.35) * (fres * 0.58 + spec * 0.85 + strata * 0.20);
    darkCol += mix(acc, vec3(1.0), 0.32) * sliceGlow * 0.72;

    // Light theme: solid saturated glazed ceramic/lacquer pigment with deep ink ribs
    vec3 lightCol = mix(baseCol * 0.88, ink, 0.10) * (0.58 + 0.46 * ndl);
    lightCol = mix(lightCol, mix(ink, baseCol, 0.28), strata * 0.28 + pow(max(1.0 - ndl, 0.0), 2.0) * 0.25);
    lightCol += mix(baseCol, vec3(1.0), 0.42) * spec * 0.42;
    lightCol = mix(lightCol, acc, clamp(sliceGlow * 0.65, 0.0, 0.82));

    vec3 col = mix(darkCol, lightCol, isL);
    float zFade = smoothstep(21.0, 15.0, abs(zWorld));
    float alpha = mix(mix(0.94, 0.62, isFuture), mix(0.96, 0.70, isFuture), isL);
    alpha = clamp(alpha + sliceGlow * 0.22, 0.0, 0.98) * zFade;

    FRAGCOLOR = vec4(col * alpha, alpha);
}
