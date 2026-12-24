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
    return noise3(p) * 0.52 + noise3(p * 2.07 + 1.7) * 0.28 + noise3(p * 4.13 + 3.1) * 0.14 + noise3(p * 8.21 + 5.3) * 0.06;
}

vec3 deepCol(vec3 c, float isL) {
    float hi = max(c.r, max(c.g, c.b));
    float lo = min(c.r, min(c.g, c.b));
    float sat = hi - lo;
    float k = smoothstep(0.02, 0.18, sat);
    vec3 vivid = max(c - lo * 0.78 * k, 0.0) * mix(1.0, 1.24, k);
    return mix(vivid, mix(c * 0.88, vivid * 0.78, k * 0.72), isL);
}

vec3 huePick(int i, vec3 cR, vec3 cM, vec3 cB, vec3 cC, vec3 cG, vec3 cY) {
    return i < 3 ? (i == 0 ? cR : i == 1 ? cM : cB) : i == 3 ? cC : i == 4 ? cG : i == 5 ? cY : cR;
}

vec3 hueOf(float n, float isL, vec3 cR, vec3 cM, vec3 cB, vec3 cC, vec3 cG, vec3 cY) {
    float t = mod(n, 6.0);
    int i = int(t);
    return deepCol(mix(huePick(i, cR, cM, cB, cC, cG, cY), huePick(i + 1, cR, cM, cB, cC, cG, cY), smoothstep(0.0, 1.0, t - float(i))), isL);
}

vec3 skyPalette(vec3 d, vec3 drift, float seed, float isL, vec3 sky, vec3 ink, vec3 acc,
                vec3 cR, vec3 cY, vec3 cG, vec3 cC, vec3 cB, vec3 cM) {
    float rot = seed * 6.0;
    float warp = fbm(d * 1.55 + drift + vec3(seed * 7.0, 0.0, seed * 3.0));
    float cloud = fbm(d * 2.25 + warp * 2.0 + drift.zxy);
    float bank = smoothstep(0.26, 0.78, cloud);
    float fine = fbm(d * 4.2 - warp * 1.5 + drift.yzx * 0.5);

    float left = smoothstep(0.50, -0.60, d.x + (warp - 0.5) * 0.85);
    float up = smoothstep(-0.40, 0.65, d.y + (fine - 0.5) * 0.45);
    vec3 h0 = hueOf(rot + 0.0, isL, cR, cM, cB, cC, cG, cY);
    vec3 h1 = hueOf(rot + 2.0, isL, cR, cM, cB, cC, cG, cY);
    vec3 h2 = hueOf(rot + 3.6, isL, cR, cM, cB, cC, cG, cY);
    vec3 h3 = hueOf(rot + 5.0, isL, cR, cM, cB, cC, cG, cY);

    vec3 hue = mix(h1, h0, left);
    hue = mix(hue, h2, up * 0.62);
    hue = mix(hue, h3, smoothstep(0.54, 0.78, fine) * 0.50);

    float core = exp(-max(0.0, length(d.xy)) * 2.4) * smoothstep(-0.1, -0.95, d.z);
    float corner = clamp(dot(d.xy, d.xy), 0.0, 1.0);
    if (isL < 0.5) {
        // Rich dark velvet base infused deeply with theme color so fibers pop cleanly
        vec3 darkCol = sky * 0.22 + hue * (0.09 + 0.24 * bank + 0.09 * fine * fine);
        darkCol += mix(h0, h2, 0.5) * core * (0.20 + 0.14 * bass + 0.18 * kick);
        darkCol += deepCol(acc, isL) * (bank * bank * bank) * (0.12 + 0.12 * energy);
        // Soft luminous rim fading cleanly without harsh box vignette
        darkCol *= mix(1.0, 0.52, smoothstep(0.32, 1.0, corner));
        return darkCol;
    }
    // Light theme: tactile cotton paper with soft watercolor washes of theme hues
    float tooth = (hash2(d.xy * 210.0 + d.z * 90.0) - 0.5) * 0.025;
    vec3 paper = mix(sky, vec3(1.0), 0.08 * (1.0 - smoothstep(0.0, 0.1, max(sky.r, max(sky.g, sky.b)) - min(sky.r, min(sky.g, sky.b)))));
    vec3 wash = mix(paper, hue, 0.14 + 0.28 * bank + 0.06 * core);
    wash = mix(wash, deepCol(acc, isL), smoothstep(0.64, 0.90, fine) * 0.13);
    wash += tooth;
    wash = mix(wash, mix(paper, ink, 0.08), smoothstep(0.50, 1.0, corner) * 0.24);
    return wash;
}

void MAIN()
{
    vec3 d = normalize(dir);
    float a = time * 0.011;
    vec3 drift = vec3(sin(a), cos(a * 2.0 + 0.8) * 0.5, cos(a)) * 2.0;

    vec3 col;
    if (shifting > 0.5) {
        vec3 colB = skyPalette(d, drift, bSeed, bLight, bSky.rgb, bInk.rgb, bAcc.rgb,
                               bR.rgb, bY.rgb, bG.rgb, bC.rgb, bB.rgb, bM.rgb);
        vec3 colA = skyPalette(d, drift, aSeed, aLight, aSky.rgb, aInk.rgb, aAcc.rgb,
                               aR.rgb, aY.rgb, aG.rgb, aC.rgb, aB.rgb, aM.rgb);
        // 4D wave sweeping cleanly across the heavens during ThemeShift
        float field = dot(d, normalize(vec3(0.58, 0.68, 0.45))) * 0.55
                    + (fbm(d * 2.3 + drift * 0.4) - 0.5) * 0.30
                    + length(d.xy) * 0.16;
        float front = mix(-1.25, 1.25, smoothstep(0.0, 1.0, shiftP));
        float m = smoothstep(front + 0.16, front - 0.16, field);
        float x = (field - front) / 0.12;
        float crest = exp(-x * x) * sin(clamp(shiftP, 0.0, 1.0) * 3.14159265);
        col = mix(colB, colA, m);
        vec3 rimCol = mix(deepCol(aAcc.rgb, aLight), deepCol(bAcc.rgb, bLight), 0.4);
        col += mix(rimCol, mix(rimCol, vec3(1.0), 0.25), 1.0 - aLight) * crest * mix(0.55, 0.28, aLight);
    } else {
        col = skyPalette(d, drift, aSeed, aLight, aSky.rgb, aInk.rgb, aAcc.rgb,
                         aR.rgb, aY.rgb, aG.rgb, aC.rgb, aB.rgb, aM.rgb);
    }

    float grain = (hash2(gl_FragCoord.xy) - 0.5) / 255.0;
    FRAGCOLOR = vec4(sqrt(clamp(col, 0.0, 1.0)) + grain, 1.0);
}
