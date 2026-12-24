VARYING vec3 worldPos;
VARYING vec3 worldNrm;
VARYING vec2 uv;
VARYING float shiftMix;
VARYING float shiftCrest;

vec3 deepCol(vec3 c, float isL) {
    float hi = max(c.r, max(c.g, c.b));
    float lo = min(c.r, min(c.g, c.b));
    float sat = hi - lo;
    float k = smoothstep(0.02, 0.18, sat);
    vec3 vivid = max(c - lo * 0.78 * k, 0.0) * mix(1.0, 1.18, k);
    return mix(vivid, mix(c * 0.80, vivid * 0.70, k * 0.82), isL);
}

void MAIN()
{
    vec3 n = normalize(worldNrm);
    vec3 v = normalize(CAMERA_POSITION - worldPos);
    vec3 L1 = normalize(vec3(0.6, 0.7, 0.5));
    vec3 L2 = normalize(vec3(-0.7, -0.3, 0.4));

    float isL = mix(bLight, aLight, shiftMix);
    vec3 ink = mix(bInk.rgb, aInk.rgb, shiftMix);
    vec3 acc = mix(deepCol(bAcc.rgb, bLight), deepCol(aAcc.rgb, aLight), shiftMix);
    vec3 sec = mix(deepCol(bM.rgb, bLight), deepCol(aM.rgb, aLight), shiftMix);
    vec3 sky = mix(bSky.rgb, aSky.rgb, shiftMix);

    float ndl = 0.5 + 0.5 * max(dot(n, L1), 0.0);
    float rim = pow(max(1.0 - max(dot(n, v), 0.0), 0.0), 2.5);
    float spec = pow(max(dot(reflect(-L1, n), v), 0.0), 18.0);
    float bevel = smoothstep(0.25, 0.55, uv.y) * (1.0 - smoothstep(0.65, 0.9, uv.y));
    float side = smoothstep(0.7, 0.95, uv.y);

    // Sculpted luminous porcelain/metal mark on dark themes; deep engraved ink-and-enamel on light themes
    vec3 darkBody = mix(mix(ink, acc, 0.35), sec, side * 0.65) * ndl;
    darkBody += mix(acc, vec3(1.0), 0.5) * (bevel * 0.65 + rim * 0.85 + spec * 0.9);
    darkBody += mix(ink, vec3(1.0), 0.3) * (1.0 - side) * (0.28 + 0.45 * kick + 0.35 * exp(-pulse * 2.0));

    vec3 lightBody = mix(ink, acc, 0.25 + 0.45 * side) * (0.72 + 0.28 * ndl);
    lightBody = mix(lightBody, mix(sky, acc, 0.45), bevel * 0.55 + spec * 0.4);
    lightBody += acc * rim * 0.35;

    vec3 col = mix(darkBody, lightBody, isL);
    col = mix(col, mix(acc, vec3(1.0), 0.55 * (1.0 - aLight)), shiftCrest * 0.9);
    FRAGCOLOR = vec4(col, 1.0);
}
