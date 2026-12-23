VARYING vec3 world;

void MAIN()
{
    vec2 p = world.xz;
    // Avenues run every 30, between groups of three buildings.
    vec2 g = abs(fract(p / 30.0) - 0.5) * 30.0;
    vec2 off = 15.0 - g;
    float road = 1.0 - smoothstep(2.0, 2.6, min(off.x, off.y));
    float blur = fwidth(p.x) + fwidth(p.y);
    float dash = (1.0 - smoothstep(0.12, 0.3, min(off.x, off.y))) * exp(-blur * 0.8);

    vec2 uv = vec2(p.x, -p.y) / 750.0 + 0.5;
    vec3 m = textureLod(mask, clamp(uv, 0.0, 1.0), 2.0).rgb;
    float along = clamp(0.5 - p.y / 450.0, 0.0, 1.0);
    vec3 hue = mix(mix(hueC.rgb, hueA.rgb, smoothstep(0.0, 0.6, along)), hueB.rgb, smoothstep(0.6, 1.0, along));

    float away = distance(p, outage.xy), age = time - outage.z;
    float dark = step(away, age * 210.0) * step((age - 2.2) * 210.0, away) * step(age, 9.0);

    float t = distance(p, touch.xz);
    vec3 col = sky.rgb * 0.35 + mix(hueD.rgb, ink.rgb, 0.4) * (road * 0.34 + dash * 0.9) * (1.0 - dark);
    col += hue * m.b * (0.9 + kick * 0.7) * (1.0 - dark * 0.8);
    col += ink.rgb * exp(-t * t * 0.0009) * touching * 0.35;
    vec3 paper = mix(sky.rgb, ink.rgb, 0.05 + road * 0.10 + dash * 0.1);
    paper = mix(paper, hue, m.b * 0.45 + exp(-t * t * 0.0009) * touching * 0.3);
    float far = smoothstep(500.0, 1500.0, distance(world, CAMERA_POSITION));
    vec3 haze = mix(sky.rgb * 0.55 + mix(hueB.rgb, hueA.rgb, 0.5) * 0.30, mix(vec3(1.0), sky.rgb, 0.5), light);
    FRAGCOLOR = vec4(mix(mix(col, paper, light), haze, far), 1.0);
}
