VARYING vec2 uv;
VARYING vec3 worldPos;
VARYING vec3 nrm;
VARYING float shellIdx;
VARYING float shiftMix;
VARYING float shiftCrest;

vec3 deepCol(vec3 c, float isL) {
    float hi = max(c.r, max(c.g, c.b));
    float lo = min(c.r, min(c.g, c.b));
    float sat = hi - lo;
    float k = smoothstep(0.02, 0.18, sat);
    vec3 vivid = max(c - lo * 0.78 * k, 0.0) * mix(1.0, 1.2, k);
    return mix(vivid, mix(c * 0.85, vivid * 0.74, k * 0.78), isL);
}

vec3 hueOf(float n, float isL, vec3 cR, vec3 cM, vec3 cB, vec3 cC, vec3 cG, vec3 cY) {
    float t = mod(n, 6.0);
    int i = int(t);
    vec3 all[7] = vec3[7](cR, cM, cB, cC, cG, cY, cR);
    return deepCol(mix(all[i], all[i + 1], smoothstep(0.0, 1.0, t - float(i))), isL);
}

void MAIN()
{
    float idx = floor(shellIdx + 0.5);
    vec3 v = normalize(CAMERA_POSITION - worldPos);
    vec3 n = normalize(nrm);
    if (dot(n, v) < 0.0) n = -n;
    float fres = pow(max(1.0 - max(dot(n, v), 0.0), 0.0), 3.0);

    float isL = mix(bLight, aLight, shiftMix);
    vec3 colB = hueOf(bSeed * 6.0 + uv.x * 6.0 + idx * 1.1, bLight, bR.rgb, bM.rgb, bB.rgb, bC.rgb, bG.rgb, bY.rgb);
    vec3 colA = hueOf(aSeed * 6.0 + uv.x * 6.0 + idx * 1.1, aLight, aR.rgb, aM.rgb, aB.rgb, aC.rgb, aG.rgb, aY.rgb);
    vec3 hue = mix(colB, colA, shiftMix);
    vec3 acc = mix(deepCol(bAcc.rgb, bLight), deepCol(aAcc.rgb, aLight), shiftMix);

    float alpha = fres * mix(0.11, 0.14, isL) * (1.0 + 0.35 * energy) + shiftCrest * 0.24;
    alpha = clamp(alpha, 0.0, 0.42);

    vec3 col = mix(hue, acc, 0.32 * fres);
    col = mix(col, mix(acc, vec3(1.0), 0.25 * (1.0 - aLight)), shiftCrest * 0.72);
    FRAGCOLOR = vec4(col * alpha, alpha);
}
