VARYING vec2 spot;

uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash1(int i) { return float(scramble(uint(i) + 0x3c6ef372u) >> 8) / 16777216.0; }
float rays(float a, float many, int seed)
{
    float x = (a / 6.2831853 + 0.5) * many, f = fract(x);
    int i = int(floor(x)), n = int(many);
    return mix(hash1(i % n + seed), hash1((i + 1) % n + seed), f * f * (3.0 - 2.0 * f));
}
// Going through the light: rays from the middle, drowned in green at its height.
void MAIN()
{
    vec2 q = spot * vec2(aspect, 1.0);
    float r = length(q), a = atan(q.y, q.x);
    float beam = rays(a, 60.0, 0) * 0.5 + rays(a, 170.0, 100) * 0.5;
    float fine = pow(rays(a, 420.0, 400), 5.0);
    float out_ = smoothstep(0.0, 1.5, r);
    float core = exp(-r * r * 3.0);
    float strong = clamp(flash * 1.5 - (1.0 - beam) * (1.0 - flash) * 1.4, 0.0, 1.0);
    // Broken along the way too, so they are seen to fly.
    float go = 0.5 + 0.5 * sin(log(r + 0.05) * 5.0 - time * 14.0 + beam * 25.0);
    vec3 hue = mix(hueG.rgb, hueC.rgb, smoothstep(0.35, 0.75, rays(a, 9.0, 900)) * out_);
    vec3 col = hue * (0.10 + 0.95 * beam * beam * (0.6 + 0.7 * go)) + mix(hueY.rgb, vec3(1.0), 0.35) * fine * out_ * (0.6 + 1.4 * go);
    col += mix(mix(hueG.rgb, hueY.rgb, 0.4), vec3(1.0), 0.55) * core * (0.5 + 0.7 * flash);
    col = mix(col, mix(sky.rgb, hue, 0.25 + 0.35 * beam), light);
    FRAGCOLOR = vec4(col, strong * strong);
}
