VARYING vec3 world;
VARYING vec4 trait;
VARYING vec2 calm;

// The paper the print is on, the same grain over everything.
// Whole numbers: a hash made of sines differs from pixel to pixel on Apple GPUs.
uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash2(vec2 p) { ivec2 i = ivec2(floor(p * 64.0 + 0.5)); return float(scramble(uint(i.x) + scramble(uint(i.y) + 0x3c6ef372u)) >> 8) / 16777216.0; }
float noise(vec2 p)
{
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash2(i), hash2(i + vec2(1, 0)), f.x), mix(hash2(i + vec2(0, 1)), hash2(i + vec2(1, 1)), f.x), f.y);
}
vec3 print_(vec3 c)
{
    vec2 p = FRAGCOORD.xy * (1080.0 / tallness);
    float grain = noise(p * 0.9) * 0.5 + noise(p * vec2(0.05, 0.6)) * 0.3 + noise(p * 0.012) * 0.5;
    return c * (0.90 + 0.16 * grain);
}

float stripe(float x, float wide)
{
    float w = fwidth(x), d = abs(fract(x) - 0.5);
    return mix(smoothstep(wide + w, wide - w, d), wide * 2.0, smoothstep(0.35, 0.9, w));
}

const float LAP = 6283.1853;    // scene.loop: `time` starts over here
// Noise does not come round like a wave does, so MAIN paints the last seconds of a lap twice and blends.
vec3 paint(float time)
{
    float k = trait.x, tall = trait.y, s = trait.z;
    vec3 deep = mix(mix(sky.rgb * 0.55, hueA.rgb, 0.10), mix(hueA.rgb, ink.rgb, 0.30), light);
    vec3 mid = mix(mix(sky.rgb, hueA.rgb, 0.42), mix(hueA.rgb, sky.rgb, 0.30), light);
    vec3 pale = mix(mix(sky.rgb, hueC.rgb, 0.62), mix(hueC.rgb, sky.rgb, 0.60), light);
    vec3 foam = mix(mix(ink.rgb, sky.rgb, 0.06), mix(sky.rgb, vec3(1.0), 0.75), light);
    vec3 line = mix(sky.rgb * 0.25, mix(ink.rgb, hueA.rgb, 0.35), light);

    // The calm sea: flat steps of color and thin cut lines that follow the swell.
    float h = world.y + noise(calm * vec2(0.07, 0.16)) * 1.8;
    vec3 col = mix(deep, mid, smoothstep(-0.04, 0.04, (h - 0.1) / max(fwidth(h) * 8.0, 0.8)));
    col = mix(col, pale, stripe(h * 0.62 + calm.y * 0.045, 0.10) * 0.55);
    float cap = noise(calm * vec2(0.16, 0.5) + vec2(time * 0.25, 0.0)) + 0.16 * h;
    float cw = fwidth(cap) + 0.01;
    col = mix(col, line, smoothstep(0.98 - cw, 0.98 + cw, cap) * 0.6);
    col = mix(col, foam, smoothstep(1.03 - cw, 1.03 + cw, cap));

    // The great wave: stripes run up its face, and its edge breaks into claws.
    float big = smoothstep(4.0, 12.0, tall) * smoothstep(0.10, 0.30, k);
    float fw = fwidth(s) + 0.05;
    float on = smoothstep(5.0, 11.0, tall);
    if (tall > 4.0) {
        float up = calm.y * 0.135 + 0.35 * noise(vec2(s * 0.12, calm.y * 0.1));
        vec3 face = mix(deep, mid, stripe(up, 0.24));
        face = mix(face, pale, stripe(up + 0.5, 0.10));
        face = mix(face, face * 0.75 + deep * 0.1, smoothstep(0.0, 9.0, s) * smoothstep(0.98, 0.6, k));
        col = mix(col, face, big);
        float claw = 0.5 + 0.5 * sin(calm.y * 1.15 + 2.5 * noise(vec2(calm.y * 0.35, time * 0.3)));
        float curl = noise(vec2(calm.y * 0.8, s * 0.6 - time * 0.5));
        float edge = s > 0.0 ? 1.8 + 5.4 * claw * (0.5 + curl) : -(2.5 + 5.0 * noise(vec2(calm.y * 0.5, 4.0 + time * 0.15)) + 3.5 * curl);
        float in_ = s > 0.0 ? edge - s : s - edge;
        col = mix(col, line, smoothstep(-fw - 0.45, -0.45, in_) * on);
        col = mix(col, foam, smoothstep(-fw, fw * 0.2, in_) * on);
        // Curls cut into the foam.
        float cut = abs(noise(vec2(calm.y * 1.1, s * 0.9) + time * 0.12) - 0.5);
        col = mix(col, mix(foam, pale, 0.8), smoothstep(0.045, 0.02, cut) * smoothstep(0.0, 0.8, in_) * on);
    }
    // Where it has just broken, froth spreads on the water.
    float froth = noise(calm * 0.55 + time * 0.2) + 0.35 * exp(-(calm.x - spill.x) * (calm.x - spill.x) * 0.002025) - 0.5 + 0.55 * spill.y * exp(-(calm.x - spill.x) * (calm.x - spill.x) * 0.001024 - (calm.y - 8.0) * (calm.y - 8.0) * 0.0009);
    col = mix(col, foam, smoothstep(0.52, 0.56, froth) * step(0.01, spill.y) * (1.0 - on));

    // The sun, in dashes on the water below it.
    vec3 v = world - CAMERA_POSITION;
    float x = v.x / max(-v.z, 0.1) - sun.x, y = v.y / max(-v.z, 0.1);
    float dash = noise(vec2(x * 9.0 + time * 0.1, calm.y * mix(0.30, 0.05, trait.w) + time * 0.5));
    float path = step(0.0, sun.z * (0.95 - 0.5 * smoothstep(0.0, -0.35, y)) * (0.45 + 0.9 * dash) - abs(x)) * step(0.42, dash);
    col = mix(col, mix(hueE.rgb, hueD.rgb, 0.25) * mix(1.15, 1.0, light), path * 0.85 * (1.0 - big) * smoothstep(-20.0, -60.0, calm.y));
    vec3 dawn = mix(mix(sky.rgb, hueE.rgb, 0.34), mix(sky.rgb, hueE.rgb, 0.30), light);
    col = mix(col, dawn, trait.w * 0.9);
    return print_(col);
}

void MAIN()
{
    vec3 col = paint(time);
    if (time > LAP - 6.0) col = mix(col, paint(time - LAP), smoothstep(LAP - 6.0, LAP, time));
    FRAGCOLOR = vec4(col, 1.0);
}
