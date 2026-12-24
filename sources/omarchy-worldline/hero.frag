VARYING vec3 worldPos;
VARYING vec3 worldNrm;
VARYING vec2 uv;
VARYING float shiftMix;

vec3 deepCol(vec3 c, float isL) {
    float hi = max(c.r, max(c.g, c.b));
    float lo = min(c.r, min(c.g, c.b));
    float sat = hi - lo;
    float k = smoothstep(0.02, 0.18, sat);
    vec3 vivid = max(c - lo * 0.78 * k, 0.0) * mix(1.0, 1.18, k);
    return mix(vivid, mix(c * 0.80, vivid * 0.70, k * 0.82), isL);
}

void MAIN() {
    vec3 n = normalize(worldNrm);
    vec3 v = normalize(CAMERA_POSITION - worldPos);
    vec3 L = normalize(vec3(0.55, 0.78, 0.55));
    float ndl = 0.5 + 0.5 * max(dot(n, L), 0.0);
    float rim = pow(max(1.0 - max(dot(n, v), 0.0), 0.0), 2.4);
    float spec = pow(max(dot(reflect(-L, n), v), 0.0), 22.0);
    float side = smoothstep(0.65, 0.95, uv.y);

    float isL = mix(bLight, aLight, shiftMix);
    vec3 ink = mix(bInk.rgb, aInk.rgb, shiftMix);
    vec3 acc = mix(deepCol(bAcc.rgb, bLight), deepCol(aAcc.rgb, aLight), shiftMix);
    vec3 sky = mix(bSky.rgb, aSky.rgb, shiftMix);

    vec3 darkCol = mix(mix(ink, acc, 0.35), acc, side * 0.75) * ndl + mix(acc, vec3(1.0), 0.58) * (rim * 0.9 + spec * 0.95 + 0.25 * kick);
    vec3 lightCol = mix(ink, acc, 0.22 + 0.42 * side) * (0.76 + 0.24 * ndl) + mix(sky, vec3(1.0), 0.4) * spec * 0.4;
    FRAGCOLOR = vec4(mix(darkCol, lightCol, isL), 1.0);
}
