VARYING vec3 dir;

uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash2(vec2 p) { ivec2 i = ivec2(floor(p + 0.5)); return float(scramble(uint(i.x) + scramble(uint(i.y) + 0x3c6ef372u)) >> 8) / 16777216.0; }
uint at3(vec3 p) { ivec3 i = ivec3(floor(p + 0.5)); return scramble(uint(i.x) * 0x9e3779b1u + uint(i.y) * 0x85ebca77u + uint(i.z) * 0xc2b2ae3du + 0x3c6ef372u); }
float noise3(vec3 p) {
    vec3 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float n000 = float(at3(i + vec3(0.0, 0.0, 0.0)) >> 8) / 16777216.0;
    float n100 = float(at3(i + vec3(1.0, 0.0, 0.0)) >> 8) / 16777216.0;
    float n010 = float(at3(i + vec3(0.0, 1.0, 0.0)) >> 8) / 16777216.0;
    float n110 = float(at3(i + vec3(1.0, 1.0, 0.0)) >> 8) / 16777216.0;
    float n001 = float(at3(i + vec3(0.0, 0.0, 1.0)) >> 8) / 16777216.0;
    float n101 = float(at3(i + vec3(1.0, 0.0, 1.0)) >> 8) / 16777216.0;
    float n011 = float(at3(i + vec3(0.0, 1.0, 1.0)) >> 8) / 16777216.0;
    float n111 = float(at3(i + vec3(1.0, 1.0, 1.0)) >> 8) / 16777216.0;
    return mix(
        mix(mix(n000, n100, f.x), mix(n010, n110, f.x), f.y),
        mix(mix(n001, n101, f.x), mix(n011, n111, f.x), f.y),
        f.z
    );
}
float fbm(vec3 p) {
    return noise3(p) * 0.52 + noise3(p * 2.07 + 1.3) * 0.28 + noise3(p * 4.13 + 2.9) * 0.14 + noise3(p * 8.17 + 4.7) * 0.06;
}

vec3 deepCol(vec3 c, float isL) {
    float hi = max(c.r, max(c.g, c.b));
    float lo = min(c.r, min(c.g, c.b));
    float sat = hi - lo;
    float k = smoothstep(0.02, 0.18, sat);
    vec3 vivid = max(c - lo * 0.78 * k, 0.0) * mix(1.0, 1.24, k);
    return mix(vivid, mix(c * 0.88, vivid * 0.78, k * 0.72), isL);
}

vec3 hueOf(float n, float isL, vec3 cR, vec3 cM, vec3 cB, vec3 cC, vec3 cG, vec3 cY) {
    float t = mod(n, 6.0);
    int i = int(t);
    vec3 all[7] = vec3[7](cR, cM, cB, cC, cG, cY, cR);
    return deepCol(mix(all[i], all[i + 1], smoothstep(0.0, 1.0, t - float(i))), isL);
}

vec3 skyPalette(vec3 d, vec3 drift, float seed, float isL, vec3 sky, vec3 ink, vec3 acc,
                vec3 cR, vec3 cY, vec3 cG, vec3 cC, vec3 cB, vec3 cM) {
    float rot = seed * 6.0;
    float warp = fbm(d * 1.45 + drift + vec3(seed * 9.0, 0.0, 0.0));
    float cloud = fbm(d * 2.1 + warp * 1.8 + drift.zxy);
    float haze = smoothstep(-0.32, 0.18, -d.y);
    float horizon = exp(-abs(d.y + 0.08) * 5.2);

    vec3 h0 = hueOf(rot + 0.5, isL, cR, cM, cB, cC, cG, cY);
    vec3 h1 = hueOf(rot + 2.3, isL, cR, cM, cB, cC, cG, cY);
    vec3 h2 = hueOf(rot + 4.1, isL, cR, cM, cB, cC, cG, cY);
    vec3 ac = deepCol(acc, isL);

    vec3 hue = mix(h0, h1, smoothstep(-0.6, 0.6, d.x + (warp - 0.5) * 0.8));
    hue = mix(hue, h2, smoothstep(0.1, 0.8, d.y) * 0.65);

    // Rich deep atmospheric velvet so iridescent pearl glass shines dramatically
    vec3 darkCol = sky * 0.16 + hue * (0.09 + 0.22 * cloud);
    darkCol += mix(ac, h1, 0.45) * horizon * (0.28 + 0.16 * bass);
    darkCol += h2 * haze * 0.09;
    darkCol += mix(h0, vec3(1.0), 0.25) * exp(-max(0.0, length(d.xy - vec2(0.0, 0.08))) * 2.1) * (0.18 + 0.14 * kick);

    // Light theme: rich watercolor paper washes with deep theme pigment across the sky
    vec3 paper = mix(sky, hue, 0.18);
    vec3 wash = mix(paper, hue, 0.22 + 0.34 * cloud + 0.22 * horizon);
    wash = mix(wash, mix(ac, hue, 0.4), horizon * 0.38);
    wash = mix(wash, mix(sky, ink, 0.16), smoothstep(0.42, 0.95, d.y) * 0.28);
    return mix(darkCol, wash, isL);
}

void MAIN()
{
    vec3 d = normalize(dir);
    float a = time * 0.010;
    vec3 drift = vec3(sin(a), cos(a * 2.0) * 0.4, cos(a)) * 1.8;

    vec3 colB = skyPalette(d, drift, bSeed, bLight, bSky.rgb, bInk.rgb, bAcc.rgb,
                           bR.rgb, bY.rgb, bG.rgb, bC.rgb, bB.rgb, bM.rgb);
    vec3 colA = skyPalette(d, drift, aSeed, aLight, aSky.rgb, aInk.rgb, aAcc.rgb,
                           aR.rgb, aY.rgb, aG.rgb, aC.rgb, aB.rgb, aM.rgb);

    // Peeling sheet diagonal wave across the dome
    float field = dot(d, normalize(vec3(-0.62, 0.56, 0.55))) * 0.62 + (fbm(d * 2.2) - 0.5) * 0.18;
    float front = mix(-1.2, 1.2, smoothstep(0.0, 1.0, shiftP));
    float m = smoothstep(front + 0.14, front - 0.14, field);
    float inShift = step(0.001, shiftP) * step(shiftP, 0.999);
    float crest = exp(-pow((field - front) / 0.10, 2.0)) * sin(clamp(shiftP, 0.0, 1.0) * 3.14159265) * inShift;

    vec3 col = mix(colB, colA, m);
    vec3 rim = mix(deepCol(aAcc.rgb, aLight), deepCol(bAcc.rgb, bLight), 0.35);
    col += mix(rim, vec3(1.0), 0.28 * (1.0 - aLight)) * crest * mix(0.65, 0.35, aLight);

    float grain = (hash2(gl_FragCoord.xy) - 0.5) / 255.0;
    FRAGCOLOR = vec4(sqrt(clamp(col, 0.0, 1.0)) + grain, 1.0);
}
