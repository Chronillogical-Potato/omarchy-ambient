VARYING vec3 world;
VARYING vec3 side;
VARYING vec4 trait;
VARYING float across;
VARYING float thin;

// How loud the music is at t, from its lowest band (0) to its highest (1).
float heard(float t)
{
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i / 4][i % 4], spectrum[j / 4][j % 4], b - float(i));
}
// Waves on their way out from the heart: how long ago each one left.
float waves(float d)
{
    vec4 q = (vec4(d) - ages * 34.0 + 2.0) * 0.28;
    vec4 w = exp(-q * q) * exp(-ages * 0.55);
    return w.x + w.y + w.z + w.w;
}

void MAIN()
{
    float far = trait.y, d = abs(far);
    if (d > grown) discard;
    vec3 toEye = normalize(CAMERA_POSITION - world);
    // Up close every fiber is a lock of five hairs.
    float lane = (across * 0.5 + 0.5) * 5.0, near = 1.0 - smoothstep(0.10, 0.34, fwidth(lane));
    float hairy = fract(lane) * 2.0 - 1.0;
    float t = mix(across, across * 0.45 + hairy * 0.72, near);
    float id = fract(trait.x + floor(lane) * 0.0137 * step(0.02, near)), r = mix(fract(trait.x * 17.31), fract(id * 17.31), near * 0.75);
    vec3 n = normalize(side * t * 0.92 + toEye * sqrt(max(1.0 - t * t * 0.85, 0.02)));

    // From fire at the heart through green to the night at the ends.
    vec3 hue = mix(hueG.rgb, hueC.rgb, smoothstep(9.0, 24.0, d) * (0.55 + 0.45 * r));
    hue = mix(hue, mix(hueL.rgb, hueM.rgb, smoothstep(0.45, 0.75, r)), smoothstep(20.0, 40.0, far) * 0.85);
    hue = mix(hue, hueY.rgb, exp(-d * 0.11) * r * r * 0.9);

    // Light runs along them, each in its own time.
    float run = 0.5 + 0.5 * sin(d * (0.32 + 0.25 * r) - time * (1.4 + floor(r * 1200.0) * 0.001) + trait.x * 80.0 + r);
    run = run * run * run; run *= run * run;
    float some = smoothstep(0.35, 1.0, fract(id * 7.77));
    float heat = exp(-d * 0.075);
    float loud = heard(d / 44.0);
    float glow = heat * heat * (0.22 + 1.7 * r * r * r + 0.6 * bass) + run * some * (0.30 + 2.2 * heat + 0.9 * loud) + loud * loud * 0.30;
    glow += waves(d) * (0.55 + 0.65 * r);
    // The far wall of the heart stays dim, for the mark to stand out.
    glow *= mix(1.0, 0.30, exp(-d * d * 0.035) * smoothstep(2.6, -1.5, world.z));
    glow *= power;
    if (pulled > 0.0) {
        hue = mix(mix(hueG.rgb, hueY.rgb, 0.75 * r * r), hueM.rgb, step(0.9, r) * (1.0 - lit));
        float front = smoothstep(0.0, 9.0, lit * 95.0 - d);
        glow = front * (0.45 + 1.3 * r * r + run) + run * some * 0.10 + 0.02;
    }

    // Wood by the light of the heart and of the clouds behind.
    vec3 toHeart = normalize(vec3(0.0, 1.0, 5.0) - world);
    float edge = 1.0 - max(dot(n, toEye), 0.0);
    float sun = max(dot(n, toHeart), 0.0) * exp(-length(world) * 0.035);
    vec3 bark = mix(sky.rgb * 0.30, hue, 0.035);
    vec3 col = bark * (0.35 + 0.9 * max(n.y * 0.6 + 0.4, 0.0)) + hue * sun * 0.30 * power;
    col += mix(hueC.rgb, hueL.rgb, smoothstep(0.0, 40.0, world.y)) * edge * edge * 0.12;
    col += hue * glow * (1.0 - 0.55 * edge) * mix(0.35, 1.0, thin);
    col += mix(hueY.rgb, vec3(1.0), 0.35) * max(glow - 0.70, 0.0) * 0.8;
    // The gaps between them are deep.
    col *= mix(1.0, 1.0 - 0.75 * smoothstep(0.55, 1.0, abs(hairy)), near * (1.0 - light * 0.6));

    // On paper it is ink, and light is color.
    vec3 drawn = mix(mix(ink.rgb, hue, 0.35), hue, clamp(glow * 1.1, 0.0, 0.9)) * (0.82 + 0.30 * max(n.y, 0.0));
    col = mix(col, mix(sky.rgb, drawn, mix(0.55, 1.0, thin)), light);

    // Air between here and there.
    float air = (1.0 - exp(-max(trait.w - reach * 0.80, 0.0) * 0.020)) * mix(0.75, 0.40, light) * (1.0 - pulled);
    col = mix(col, mix(mix(sky.rgb * 0.55, mix(hueC.rgb, hueL.rgb, smoothstep(5.0, 38.0, world.y)), 0.20), mix(sky.rgb, hueC.rgb, 0.25), light), air);
    FRAGCOLOR = vec4(col, 1.0);
}
