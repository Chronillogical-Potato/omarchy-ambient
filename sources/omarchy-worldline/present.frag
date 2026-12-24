VARYING vec2 planeUv;
VARYING vec3 worldPos;

vec3 deepCol(vec3 c, float isL) {
    float hi = max(c.r, max(c.g, c.b));
    float lo = min(c.r, min(c.g, c.b));
    float sat = hi - lo;
    float k = smoothstep(0.02, 0.18, sat);
    vec3 vivid = max(c - lo * 0.78 * k, 0.0) * mix(1.0, 1.24, k);
    return mix(vivid, mix(c * 0.80, vivid * 0.70, k * 0.82), isL);
}

void MAIN() {
    vec2 uv = planeUv;
    float inShift = step(0.001, shiftP) * step(shiftP, 0.999);
    float isL = mix(bLight, aLight, inShift > 0.5 ? shiftP : 1.0);
    vec3 acc = mix(deepCol(bAcc.rgb, bLight), deepCol(aAcc.rgb, aLight), inShift > 0.5 ? shiftP : 1.0);

    float edgeD = min(min(uv.x, 1.0 - uv.x), min(uv.y, 1.0 - uv.y));
    float border = 1.0 - smoothstep(0.002, 0.010, edgeD);
    float fade = smoothstep(0.0, 0.004, edgeD);
    float scan = 0.5 + 0.5 * sin(uv.y * 72.0 + time * 1.4);

    vec2 c = (uv - 0.5) * vec2(2.0, 1.0);
    float ring = exp(-pow((length(c) - echo * 0.65) / 0.045, 2.0)) * exp(-echo * 0.8);

    float boost = 1.0 + 0.35 * kick + 0.48 * inShift;
    vec3 col = mix(acc, vec3(1.0), (0.30 * border + 0.22 * ring) * (1.0 - isL)) * boost;
    float alpha = clamp((0.03 + 0.025 * scan + 0.68 * border + 0.32 * ring) * fade * (1.0 + 0.32 * inShift), 0.0, 0.82);
    FRAGCOLOR = vec4(col * alpha, alpha);
}
