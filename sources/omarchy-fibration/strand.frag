VARYING vec2 strandUv;
VARYING vec3 worldPos;
VARYING vec3 viewNormal;
VARYING vec3 baseCol;
VARYING vec3 accCol;
VARYING vec3 inkCol;
VARYING vec4 vData;   // x: flowPhase, y: fiberPhi, z: loud, w: depthFade * fadeOut
VARYING vec3 vFx;     // x: shiftCrest, y: waveHit, z: isL

const float TAU = 6.28318530718;

void MAIN()
{
    float across = abs(strandUv.x);
    float s = strandUv.y;
    float flowPhase = vData.x;
    float fiberPhi = vData.y;
    float loud = vData.z;
    float fade = vData.w;
    float shiftCrest = vFx.x;
    float waveHit = vFx.y;
    float isL = vFx.z;

    float a2 = across * across;
    // Silky smooth glowing cross-section with soft feathered edges (zero aliasing)
    float edge = 1.0 - smoothstep(0.18, 1.0, across);
    float core = exp(-a2 * 8.5);
    float cyl = sqrt(max(1.0 - a2, 0.0));

    // Seamless luminous beads of light flowing along each circle
    float s1 = 0.5 + 0.5 * sin(s * (TAU * 2.0) + flowPhase);
    float p1_2 = s1 * s1;
    float p1 = p1_2 * p1_2 * p1_2;

    float s2 = 0.5 + 0.5 * sin(s * TAU + fiberPhi);
    float p2 = s2 * s2 * s2;
    float travel = 0.42 + 1.05 * p1 * (0.75 + 0.9 * loud + 0.65 * kick) + 0.35 * p2;

    vec3 v = normalize(CAMERA_POSITION - worldPos);
    vec3 n = normalize(viewNormal);
    vec3 L = normalize(vec3(0.45, 0.72, 0.55));
    float ndl = 0.48 + 0.52 * max(dot(n, L), 0.0);
    float rdl = max(dot(reflect(-L, n), v), 0.0);
    float r2 = rdl * rdl;
    float r4 = r2 * r2;
    float spec = r4 * r4 * r4 * cyl;

    // Dark theme: luminous silky light ribbons (never opaque yarn!)
    vec3 litDark = baseCol * (0.58 + 0.60 * ndl) * travel;
    litDark += mix(baseCol, vec3(1.0), 0.44) * core * (0.30 + 0.72 * p1 + 0.48 * loud + 0.32 * kick);
    litDark += mix(accCol, vec3(1.0), 0.45) * spec * 0.42;
    litDark += mix(accCol, vec3(1.0), 0.35) * waveHit * 0.85;

    // Light theme: translucent jewel-toned watercolor silk & fine ink contours
    vec3 inkTone = mix(baseCol * 0.85, inkCol, 0.14);
    vec3 litLight = inkTone * (0.76 + 0.24 * ndl);
    litLight = mix(litLight, mix(baseCol, vec3(1.0), 0.42), core * (0.20 + 0.38 * p1 + 0.18 * loud));
    litLight = mix(litLight, accCol, clamp(waveHit * 0.55, 0.0, 0.6));

    vec3 col = mix(litDark, litLight, isL);
    // Chromatic non-clipped energy crest along the ThemeShift front
    if (shiftCrest > 0.001) {
        vec3 crestCol = mix(accCol, vec3(1.0), 0.22 * (1.0 - isL));
        col = mix(col, crestCol * mix(1.22, 0.94, isL), clamp(shiftCrest * 0.65, 0.0, 0.72));
    }

    float alphaDark = edge * (0.14 + 0.42 * core + 0.18 * p1);
    float alphaLight = edge * (0.18 + 0.40 * core + 0.14 * cyl);
    float alpha = clamp(mix(alphaDark, alphaLight, isL) * fade * (1.0 + 0.35 * shiftCrest), 0.0, 0.78);

    FRAGCOLOR = vec4(col * alpha, alpha);
}
