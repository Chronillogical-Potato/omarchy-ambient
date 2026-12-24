VARYING vec3 worldPos;
VARYING vec2 floorUv;
VARYING float shiftMix;
VARYING float presentHit;
VARYING vec4 seen;

vec3 deepCol(vec3 c, float isL) {
    float hi = max(c.r, max(c.g, c.b));
    float lo = min(c.r, min(c.g, c.b));
    float sat = hi - lo;
    float k = smoothstep(0.02, 0.18, sat);
    vec3 vivid = max(c - lo * 0.78 * k, 0.0) * mix(1.0, 1.22, k);
    return mix(vivid, mix(c * 0.85, vivid * 0.74, k * 0.78), isL);
}

void MAIN() {
    float isL = mix(bLight, aLight, shiftMix);
    vec3 sky = mix(bSky.rgb, aSky.rgb, shiftMix);
    vec3 ink = mix(bInk.rgb, aInk.rgb, shiftMix);
    vec3 acc = mix(deepCol(bAcc.rgb, bLight), deepCol(aAcc.rgb, aLight), shiftMix);
    vec3 pastCol = mix(deepCol(bB.rgb, bLight), deepCol(aB.rgb, aLight), shiftMix);
    vec3 futCol = mix(deepCol(bM.rgb, bLight), deepCol(aM.rgb, aLight), shiftMix);

    vec2 g = worldPos.xz * 0.5;
    vec2 fw = max(fwidth(g), vec2(0.005));
    vec2 ld = abs(fract(g - 0.5) - 0.5) / fw;
    float grid = 1.0 - smoothstep(0.4, 1.5, min(ld.x, ld.y));
    vec2 gm = worldPos.xz * 0.125;
    vec2 fwm = max(fwidth(gm), vec2(0.003));
    vec2 ldm = abs(fract(gm - 0.5) - 0.5) / fwm;
    float major = 1.0 - smoothstep(0.4, 1.6, min(ldm.x, ldm.y));

    float ahead = smoothstep(presentZ - 0.5, presentZ + 0.5, worldPos.z);
    vec3 zoneTint = mix(pastCol, futCol, ahead);
    float echoWave = exp(-pow((abs(worldPos.z - presentZ) - echo * 9.0) / 1.1, 2.0)) * exp(-echo * 0.65);

    vec3 darkBase = mix(sky * 0.25, zoneTint * 0.18, 0.72);
    darkBase += mix(zoneTint, acc, 0.45) * (grid * 0.18 + major * 0.42);
    darkBase += mix(acc, vec3(1.0), 0.45) * (presentHit * 0.85 + echoWave * 0.55);

    vec3 lightBase = mix(mix(sky, vec3(1.0), 0.12), zoneTint, 0.14);
    lightBase = mix(lightBase, mix(ink, zoneTint, 0.45), clamp(grid * 0.16 + major * 0.36, 0.0, 0.72));
    lightBase = mix(lightBase, acc, clamp(presentHit * 0.58 + echoWave * 0.35, 0.0, 0.78));

    vec3 col = mix(darkBase, lightBase, isL);
    vec2 q = seen.xy / max(seen.w, 1e-4) * 0.5 + 0.5;
    vec3 farSky = texture(picture, vec2(q.x, 1.0 - q.y)).rgb;
    farSky = farSky * farSky;
    float fade = smoothstep(14.0, 34.0, length(worldPos.xz));
    FRAGCOLOR = vec4(mix(col, farSky, fade), 1.0);
}
