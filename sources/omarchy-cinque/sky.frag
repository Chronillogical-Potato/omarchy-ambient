VARYING vec3 way;

float hash(float n) { return fract(sin(n * 12.9898 + 1.7) * 43758.5453); }
float hash2(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float noise(vec2 p)
{
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash2(i), hash2(i + vec2(1, 0)), f.x), mix(hash2(i + vec2(0, 1)), hash2(i + vec2(1, 1)), f.x), f.y);
}

// The hour: a bright afternoon on light themes, the last of dusk on dark ones.
vec3 heaven(vec3 d)
{
    float up = clamp(d.y, 0.0, 1.0), near = pow(max(dot(normalize(vec3(d.x, 0.0, d.z)), normalize(vec3(sun.x, 0.0, sun.z))), 0.0), 2.0);
    vec3 rose = mix(hueB.rgb, hueD.rgb, 0.42);
    vec3 dusk = mix(sky.rgb * 0.75 + hueA.rgb * 0.16, sky.rgb * 0.75 + hueA.rgb * 0.05, sqrt(up));
    dusk = mix(dusk, rose * 0.72, exp(-up * 4.2) * (0.42 + 0.38 * near));
    vec3 day = mix(mix(sky.rgb, vec3(1.0, 0.95, 0.87), 0.55), mix(sky.rgb, mix(hueC.rgb, hueA.rgb, 0.4), 0.46), sqrt(up));
    return mix(dusk, day, light);
}
vec3 sunshine() { return mix(mix(mix(hueB.rgb, hueD.rgb, 0.55), vec3(1.0), 0.35) * 0.62, vec3(1.42, 1.22, 0.96), light); }
vec3 shade(vec3 n)
{
    vec3 night = mix(sky.rgb * 0.9 + hueA.rgb * 0.20 + ink.rgb * 0.10, sky.rgb * 0.5 + mix(hueB.rgb, hueD.rgb, 0.5) * 0.12, 0.5 - 0.5 * n.y);
    vec3 day = mix(vec3(0.42, 0.47, 0.57), vec3(0.37, 0.32, 0.27), 0.5 - 0.5 * n.y);
    return mix(night, day, light);
}
// The two lanterns and the gate they hang by.
vec3 flame() { return mix(hueD.rgb, vec3(1.0, 0.86, 0.62), 0.45); }
vec3 lanterns(vec3 p, vec3 n)
{
    vec3 sum = vec3(0.0);
    vec3 at[3] = vec3[3](vec3(-2.75, 2.0, -7.9), vec3(1.35, 2.0, -7.9), vec3(-0.7, 1.3, -7.6));
    for (int i = 0; i < 3; ++i) {
        vec3 way = at[i] - p;
        float d2 = dot(way, way);
        sum += flame() * (0.35 + 0.65 * max(dot(n, way / sqrt(d2 + 0.01)), 0.0)) * (i == 2 ? 1.5 : 1.0) / (0.5 + d2 * 0.62);
    }
    return sum * mix(1.35 + 0.8 * bass, 0.10, light);
}
vec3 lit(vec3 albedo, vec3 p, vec3 n, float reach) { return albedo * (sunshine() * max(dot(n, sun), 0.0) * reach + shade(n) + lanterns(p, n)); }

void MAIN()
{
    vec3 d = normalize(way), col = heaven(d);
    // Long thin clouds that take the color of the low sun.
    vec2 q = d.xz / (0.12 + max(d.y, 0.0));
    float c = noise(q * vec2(0.55, 1.6) + vec2(time * 0.012, 0.0)) * 0.6 + noise(q * vec2(1.4, 4.1) + vec2(time * 0.02, 3.0)) * 0.4;
    c = smoothstep(0.50, 0.95, c) * smoothstep(0.06, 0.30, d.y);
    col = mix(col, mix(mix(hueB.rgb, hueD.rgb, 0.45) * 0.85, vec3(1.0, 0.98, 0.95), light), c * mix(0.42, 0.7, light));
    // Stars, where it is dark enough for them.
    vec2 g = vec2(atan(d.x, d.z) * 60.0, d.y * 70.0), i = floor(g);
    float h = hash2(i);
    float star = step(0.965, h) * smoothstep(0.09, 0.0, length(fract(g) - 0.5 - 0.6 * (vec2(fract(h * 91.0), fract(h * 57.0)) - 0.5)));
    col += ink.rgb * star * (0.5 + 0.5 * sin(time * (1.0 + h) + h * 90.0)) * smoothstep(0.15, 0.5, d.y) * (1.0 - light) * (1.0 - c);
    // Hills far off, and groves in bloom before them.
    float a = atan(d.x, d.z) * 3.0;
    float far = 0.075 * noise(vec2(a * 0.9, 1.0)) + 0.030 * noise(vec2(a * 2.7, 5.0)) + 0.030;
    // Round crowns, one row before another.
    float grove = 0.0, own = 0.0;
    for (int i = 0; i < 3; ++i) {
        float g = a * (1.9 + 0.9 * float(i)) + float(i) * 4.7, c = floor(g), h = hash(c + float(i) * 31.0), x = (fract(g) - 0.5) * (1.6 - 0.5 * h);
        float top = (0.022 + 0.034 * h) * sqrt(max(1.0 - x * x * 2.6, 0.0)) + 0.010 * noise(vec2(a * 14.0, float(i))) + 0.005 * noise(vec2(a * 50.0, float(i)));
        if (top > grove) { grove = top; own = hash(c * 3.1 + float(i)); }
    }
    float soft = fwidth(d.y) + 1e-5;
    vec3 haze = heaven(vec3(d.x, 0.03, d.z));
    col = mix(col, mix(haze, mix(hueA.rgb * 0.30 + sky.rgb * 0.35, mix(hueE.rgb, hueA.rgb, 0.4) * 0.8, light), mix(0.72, 0.38, light)), smoothstep(far + soft, far - soft, d.y));
    float pink = smoothstep(0.25, 0.75, noise(vec2(a * 9.0, d.y * 45.0)) * 0.9 + 0.1 * own);
    vec3 leafy = mix(hueE.rgb * mix(0.16, 0.55, light), mix(hueB.rgb, hueF.rgb, 0.4) * mix(0.42, 0.95, light), pink) * (0.72 + 0.10 * own + 0.4 * noise(vec2(a * 55.0, d.y * 190.0)) + 0.25 * d.y / max(grove, 0.01));
    col = mix(col, mix(haze, leafy, 0.45), smoothstep(grove + soft, grove - soft, d.y));
    FRAGCOLOR = vec4(col, 1.0);
}
