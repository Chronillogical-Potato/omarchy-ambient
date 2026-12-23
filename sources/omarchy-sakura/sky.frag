VARYING vec3 dir;
const float LAP = 6283.1853;    // scene.loop: `time` starts over here
// Noise does not come round like a wave does, so MAIN paints the last seconds of a lap twice and blends.
float now;

// Whole numbers: a hash made of sines differs from pixel to pixel on Apple GPUs.
uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash2(vec2 p) { ivec2 i = ivec2(floor(p * 64.0 + 0.5)); return float(scramble(uint(i.x) + scramble(uint(i.y) + 0x3c6ef372u)) >> 8) / 16777216.0; }
float noise(vec2 p)
{
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash2(i), hash2(i + vec2(1, 0)), f.x), mix(hash2(i + vec2(0, 1)), hash2(i + vec2(1, 1)), f.x), f.y);
}

vec3 pond() { return mix(mix(sky.rgb * 0.5, hueB.rgb, 0.05), mix(sky.rgb, hueC.rgb, 0.25), light); }
// What is seen in the water is darker and bluer than what stands over it.
vec3 dip(vec3 c, float y) { return flip < 0.5 ? c : mix(c, pond(), 0.45 + 0.35 * smoothstep(0.0, 55.0, abs(y))); }

// Everything over the water, along a look.
vec3 heaven(vec3 v)
{
    float up = max(v.y, 0.0);
    vec3 night = mix(mix(sky.rgb * 0.95, hueB.rgb, 0.30), sky.rgb * 0.42, smoothstep(0.0, 0.62, up));
    vec3 day = mix(mix(sky.rgb, hueB.rgb, 0.22), mix(sky.rgb, hueC.rgb, 0.42), smoothstep(0.0, 0.7, up));
    vec3 col = mix(night, day, light);
    float a = acos(clamp(dot(v, moon.xyz), -1.0, 1.0)), r = a / moon.w;
    vec3 shine = mix(mix(ink.rgb, hueD.rgb, 0.22) * 1.55 + 0.08, mix(hueF.rgb, vec3(1.0), 0.22), light);
    col += mix(shine, hueB.rgb, 0.45) * (exp(-max(r - 1.0, 0.0) * 1.5) * 0.30 + exp(-max(r - 1.0, 0.0) * 6.0) * 0.18) * mix(1.35, 0.10, light) * (1.0 + kick * 0.8 + bass * 0.5);
    // Stars.
    vec2 g = vec2(atan(v.x, -v.z), v.y) * 46.0, id = floor(g);
    col += ink.rgb * step(0.93, hash2(id)) * smoothstep(0.10, 0.03, length(fract(g) - 0.5)) * (0.5 + 0.5 * sin(now * 1.3 + hash2(id) * 50.0)) * smoothstep(0.15, 0.45, up) * 0.9 * (1.0 - light);
    vec3 e = v - moon.xyz * dot(v, moon.xyz);
    float seas = noise(e.xy * 14.0 + 3.0) * 0.6 + noise(e.xy * 34.0) * 0.4;
    vec3 face = shine * (mix(0.98, 1.0, light) - mix(0.24, 0.03, light) * smoothstep(0.45, 0.75, seas)) * (1.0 - 0.18 * r * r);
    col = mix(col, face, smoothstep(1.008, 0.992, r) * mix(1.0, 0.92, light));
    // Thin clouds across it.
    float cloud = noise(vec2(v.x * 3.0 + now * 0.012, v.y * 13.0)) * 0.6 + noise(vec2(v.x * 8.0 + now * 0.02, v.y * 30.0)) * 0.4;
    col = mix(col, mix(mix(sky.rgb, hueB.rgb, 0.35), vec3(1.0), light), smoothstep(0.52, 0.85, cloud) * mix(0.30, 0.6, light) * smoothstep(0.02, 0.15, up));
    // Hills of other cherry trees, one behind another in the haze.
    float x = atan(v.x, -v.z);
    for (int i = 0; i < 3; ++i) {
        float f = float(i);
        float h = 0.115 - f * 0.034 + noise(vec2(x * (4.0 + f * 2.0) + f * 9.0, f)) * (0.075 - f * 0.015) + noise(vec2(x * 42.0, f + 3.0)) * 0.004;
        vec3 wood = mix(sky.rgb * 0.45, mix(sky.rgb, hueE.rgb, 0.45), light);
        float tuft = noise(vec2(x * 95.0, v.y * 150.0) + f * 5.0) * 0.55 + noise(vec2(x * 210.0 + v.y * 60.0, v.y * 330.0) + f * 5.0) * 0.45;
        vec3 tone = mix(wood, mix(mix(sky.rgb, hueB.rgb, 0.45), mix(hueB.rgb, vec3(1.0), 0.55), light), smoothstep(0.38, 0.72, tuft) * 0.75);
        vec3 haze = mix(mix(sky.rgb, hueB.rgb, 0.26), mix(sky.rgb, hueB.rgb, 0.16), light);
        tone = mix(tone, haze, 0.72 - f * 0.20 + 0.25 * smoothstep(h, 0.0, v.y));
        float aa = max(fwidth(v.y - h) * 1.25, 0.0025);
        col = mix(col, tone, smoothstep(h + aa, h - aa, v.y));
    }
    return col;
}

vec3 paint()
{
    vec3 v = normalize(dir), o = CAMERA_POSITION, col;
    if (v.y >= 0.0) col = heaven(v);
    else {
        float t = -o.y / v.y;
        vec2 p = o.xz + v.xz * t;
        float calm = exp(-t * 0.004);
        vec2 slope = vec2(noise(p * vec2(0.25, 0.9) + now * 0.3), noise(p * vec2(0.3, 1.1) - now * 0.25)) - 0.5;
        slope *= vec2(0.02, 0.10) * calm * (1.0 + wind);
        // A ring now and then, where a petal lands.
        for (int k = 0; k <= detail; ++k) {
            vec2 g = p / (17.0 + 6.0 * float(k)) + float(k) * 4.3, id = floor(g);
            float beat = now * 0.33 + hash2(id) * 7.0, age = fract(beat);
            vec2 c = fract(g) - 0.35 - 0.3 * vec2(hash2(id + floor(beat)), hash2(id - floor(beat)));
            float r = length(c), z = (r - age * 0.45) * 30.0;
            slope += c / max(r, 0.01) * sin(z * 2.0) * exp(-z * z * 0.6) * (1.0 - age) * (0.09 + bass * 0.16) * step(hash2(id + 3.0), 0.6);
        }
        vec3 r = reflect(v, normalize(vec3(slope.x, 1.0, slope.y)));
        r.y = abs(r.y);
        float fres = 0.52 + 0.48 * pow(1.0 - max(-v.y, 0.0), 4.0);
        col = mix(pond(), heaven(r), fres * mix(0.85, 0.8, light));
        // Petals afloat, gathered in drifts.
        vec2 q = p + vec2(now * 0.15, 0.0);
        float drift = smoothstep(0.42, 0.72, noise(q * vec2(0.035, 0.09)) + 0.30 * exp(-dot(p, p) * 0.0006));
        vec2 g = q * 0.62, id = floor(g), c = fract(g) - 0.3 - 0.4 * vec2(hash2(id), hash2(id + 9.0));
        float turn = hash2(id + 2.0) * 6.28;
        c = mat2(cos(turn), sin(turn), -sin(turn), cos(turn)) * c;
        float leaf = smoothstep(0.30, 0.24, length(c * vec2(1.0, 1.7))) * step(hash2(id + 5.0), drift * 0.85);
        leaf = mix(leaf, drift * 0.32, smoothstep(50.0, 130.0, t));
        col = mix(col, mix(hueB.rgb, mix(ink.rgb, vec3(1.0), light), 0.45) * mix(0.72, 1.0, light), leaf * 0.9);
    }
    return col;
}

void MAIN()
{
    now = time;
    vec3 col = paint();
    if (time > LAP - 6.0) {
        now = time - LAP;
        col = mix(col, paint(), smoothstep(LAP - 6.0, LAP, time));
    }
    FRAGCOLOR = vec4(col, 1.0);
}
