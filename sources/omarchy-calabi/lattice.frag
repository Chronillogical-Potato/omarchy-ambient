VARYING vec3 worldPos;
VARYING vec3 worldNrm;
VARYING float cellHue;
VARYING float shiftMix;
VARYING float shiftCrest;
VARYING vec4 seen;

vec3 deepCol(vec3 c, float isL) {
    float hi = max(c.r, max(c.g, c.b));
    float lo = min(c.r, min(c.g, c.b));
    float sat = hi - lo;
    float k = smoothstep(0.02, 0.18, sat);
    vec3 vivid = max(c - lo * 0.78 * k, 0.0) * mix(1.0, 1.22, k);
    return mix(vivid, mix(c * 0.82, vivid * 0.74, k * 0.80), isL);
}

vec3 hueOf(float n, float isL, vec3 cR, vec3 cM, vec3 cB, vec3 cC, vec3 cG, vec3 cY) {
    float t = mod(n, 6.0);
    int i = int(t);
    vec3 all[7] = vec3[7](cR, cM, cB, cC, cG, cY, cR);
    return deepCol(mix(all[i], all[i + 1], smoothstep(0.0, 1.0, t - float(i))), isL);
}

void MAIN()
{
    vec3 n = normalize(worldNrm);
    vec3 v = normalize(CAMERA_POSITION - worldPos);
    if (dot(n, v) < 0.0) n = -n;
    float fres = pow(max(1.0 - max(dot(n, v), 0.0), 0.0), 2.8);

    float isL = mix(bLight, aLight, shiftMix);
    vec3 colB = hueOf(bSeed * 6.0 + cellHue * 6.0, bLight, bR.rgb, bM.rgb, bB.rgb, bC.rgb, bG.rgb, bY.rgb);
    vec3 colA = hueOf(aSeed * 6.0 + cellHue * 6.0, aLight, aR.rgb, aM.rgb, aB.rgb, aC.rgb, aG.rgb, aY.rgb);
    vec3 hue = mix(colB, colA, shiftMix);
    vec3 acc = mix(deepCol(bAcc.rgb, bLight), deepCol(aAcc.rgb, aLight), shiftMix);
    vec3 sky = mix(bSky.rgb, aSky.rgb, shiftMix);

    vec3 L = normalize(vec3(0.55, 0.72, 0.45));
    float ndl = 0.35 + 0.65 * max(dot(n, L), 0.0);
    float spec = pow(max(dot(reflect(-L, n), v), 0.0), 22.0);

    vec3 darkCol = hue * (0.34 + 0.55 * ndl) + mix(hue, vec3(1.0), 0.45) * (fres * 0.65 + spec * 0.75);
    vec3 lightCol = mix(hue * 0.82, mix(hue, vec3(0.08), 0.18), 0.25) * (0.62 + 0.42 * ndl) + mix(hue, vec3(1.0), 0.35) * (fres * 0.32 + spec * 0.42);
    vec3 col = mix(darkCol, lightCol, isL);

    vec2 q = seen.xy / max(seen.w, 1e-4) * 0.5 + 0.5;
    vec3 farSky = texture(picture, vec2(q.x, 1.0 - q.y)).rgb;
    farSky = farSky * farSky;
    float dist = length(CAMERA_POSITION - worldPos);
    col = mix(col, farSky, smoothstep(18.0, 72.0, dist));

    col = mix(col, mix(acc, vec3(1.0), 0.35 * (1.0 - aLight)), clamp(shiftCrest * 0.75, 0.0, 0.85));
    FRAGCOLOR = vec4(col, 1.0);
}
