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
    vec3 L = normalize(vec3(0.6, 0.75, 0.5));
    float ndl = 0.5 + 0.5 * max(dot(n, L), 0.0);
    float rim = pow(max(1.0 - max(dot(n, v), 0.0), 0.0), 2.5);
    float spec = pow(max(dot(reflect(-L, n), v), 0.0), 26.0);
    float bevel = smoothstep(0.25, 0.55, uv.y) * (1.0 - smoothstep(0.65, 0.9, uv.y));
    float side = smoothstep(0.7, 0.95, uv.y);

    float isL = mix(bLight, aLight, shiftMix);
    vec3 ink = mix(bInk.rgb, aInk.rgb, shiftMix);
    vec3 acc = mix(deepCol(bAcc.rgb, bLight), deepCol(aAcc.rgb, aLight), shiftMix);
    vec3 sky = mix(bSky.rgb, aSky.rgb, shiftMix);

    vec3 darkBody = mix(mix(ink, acc, 0.3), acc, side * 0.7) * ndl;
    darkBody += mix(acc, vec3(1.0), 0.55) * (bevel * 0.7 + rim * 0.85 + spec * 1.1);
    darkBody += mix(ink, vec3(1.0), 0.25) * (1.0 - side) * (0.25 + 0.4 * kick);

    vec3 lightBody = mix(ink, acc, 0.22 + 0.4 * side) * (0.76 + 0.24 * ndl);
    lightBody = mix(lightBody, mix(sky, vec3(1.0), 0.35), bevel * 0.45 + spec * 0.45);
    lightBody += acc * rim * 0.32;

    vec3 col = mix(darkBody, lightBody, isL);
    col = mix(col, mix(acc, vec3(1.0), 0.4 * (1.0 - aLight)), shiftCrest * 0.85);
    FRAGCOLOR = vec4(col, 1.0);
}
