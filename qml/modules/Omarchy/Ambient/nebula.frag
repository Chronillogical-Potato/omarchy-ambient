VARYING vec3 dir;

float hash(vec3 p) { return fract(sin(dot(p, vec3(127.1, 311.7, 74.7))) * 43758.5453); }
float noise(vec3 p)
{
    vec3 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    vec2 o = vec2(0.0, 1.0);
    return mix(mix(mix(hash(i), hash(i + o.yxx), f.x), mix(hash(i + o.xyx), hash(i + o.yyx), f.x), f.y),
               mix(mix(hash(i + o.xxy), hash(i + o.yxy), f.x), mix(hash(i + o.xyy), hash(i + o.yyy), f.x), f.y), f.z);
}
float fbm(vec3 p) { return noise(p) * 0.53 + noise(p * 2.07) * 0.28 + noise(p * 4.1) * 0.14 + noise(p * 8.3) * 0.05; }

void MAIN()
{
    vec3 d = normalize(dir);
    vec3 drift = vec3(time * 0.02, -time * 0.013, time * 0.017);
    float warp = fbm(d * 2.0 + drift);
    float cloud = smoothstep(0.42, 0.85, fbm(d * 2.6 + warp * 1.7 + drift));
    float vein = pow(1.0 - abs(fbm(d * 3.4 - warp * 1.3 - drift) * 2.0 - 1.0), 9.0);
    vec3 hue = mix(hueA.rgb, hueB.rgb, smoothstep(0.35, 0.65, warp));
    hue = mix(hue, hueC.rgb, smoothstep(0.45, 0.8, fbm(d * 1.4 + 9.0)));
    float gain = cloud * 0.34 + vein * 0.13 + blast * 0.12;
    vec3 col = sky.rgb * mix(0.62, 1.0, light);
    col += hue * gain * (1.0 - light);
    col = mix(col, mix(sky.rgb, hue, 0.45), clamp(gain * 1.1 * light, 0.0, 0.6));

    // Two sheets of stars, on the faces of a cube so they stay round.
    vec3 a = abs(d);
    vec2 uv = a.x > a.y && a.x > a.z ? d.yz / a.x : (a.y > a.z ? d.xz / a.y : d.xy / a.z);
    float side = a.x > a.y && a.x > a.z ? sign(d.x) : (a.y > a.z ? 3.0 * sign(d.y) : 5.0 * sign(d.z));
    for (int i = 0; i < 2; ++i) {
        vec2 g = uv * (i == 0 ? 60.0 : 110.0);
        float s = hash(vec3(floor(g), side + float(i) * 11.0));
        float star = step(0.975, s) * smoothstep(0.32, 0.0, length(fract(g) - 0.5));
        col += vec3(star) * (0.5 + 0.5 * sin(time * (1.0 + fract(s * 91.0) * 3.0) + s * 700.0)) * (i == 0 ? 1.5 : 0.8) * (1.0 - light);
    }
    FRAGCOLOR = vec4(col, 1.0);
}
