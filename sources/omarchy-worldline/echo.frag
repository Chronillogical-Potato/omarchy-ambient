VARYING vec3 worldPos;
VARYING vec3 worldNrm;
VARYING vec2 uv;
VARYING float shiftMix;
VARYING float sliceGlow;

vec3 deepCol(vec3 c, float isL) {
    float hi = max(c.r, max(c.g, c.b));
    float lo = min(c.r, min(c.g, c.b));
    float sat = hi - lo;
    float k = smoothstep(0.02, 0.18, sat);
    vec3 vivid = max(c - lo * 0.78 * k, 0.0) * mix(1.0, 1.22, k);
    return mix(vivid, mix(c * 0.82, vivid * 0.72, k * 0.80), isL);
}

void MAIN() {
    float isL = mix(bLight, aLight, shiftMix);
    float distT = abs(markZ - presentZ);
    float fut = smoothstep(presentZ - 0.3, presentZ + 0.3, markZ);

    vec3 pastCol = mix(deepCol(bC.rgb, bLight), deepCol(aC.rgb, aLight), shiftMix);
    vec3 futCol = mix(deepCol(bM.rgb, bLight), deepCol(aM.rgb, aLight), shiftMix);
    vec3 acc = mix(deepCol(bAcc.rgb, bLight), deepCol(aAcc.rgb, aLight), shiftMix);
    vec3 hue = mix(pastCol, futCol, fut);

    vec3 n = normalize(worldNrm);
    vec3 v = normalize(CAMERA_POSITION - worldPos);
    float fres = pow(max(1.0 - max(dot(n, v), 0.0), 0.0), 2.0);
    float fade = exp(-distT * 0.085);

    vec3 col = mix(hue * (0.55 + 0.7 * fres), mix(hue, acc, 0.35), isL * 0.6);
    col += mix(acc, vec3(1.0), 0.45 * (1.0 - isL)) * sliceGlow * 0.85;
    float alpha = clamp((0.18 + 0.32 * fres + 0.25 * sliceGlow) * fade, 0.0, 0.78);
    FRAGCOLOR = vec4(col * alpha, alpha);
}
