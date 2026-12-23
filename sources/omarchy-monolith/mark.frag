VARYING vec3 world;
VARYING vec3 turned;
VARYING vec2 stroke;
VARYING vec2 cell;

// What the metal sees: a dark floor, a hot horizon and the aurora above.
vec3 studio(vec3 d)
{
    float h = d.y;
    vec3 c = mix(sky.rgb * 0.4, sky.rgb * 1.1, smoothstep(-0.6, 0.5, h));
    c += hueA.rgb * exp(-abs(h - 0.02) * 9.0) * 0.55;
    c += hueC.rgb * smoothstep(0.75, 0.98, sin(d.x * 3.2 + time * 0.35) * 0.5 + 0.5) * smoothstep(0.0, 0.5, h) * 0.9;
    c += hueB.rgb * smoothstep(0.8, 1.0, sin(d.x * 2.1 - d.y * 3.0 - time * 0.27) * 0.5 + 0.5) * 0.6;
    return c;
}

void MAIN()
{
    vec3 n = normalize(turned);
    vec3 toEye = normalize(CAMERA_POSITION - world);
    float facing = max(dot(n, toEye), 0.0);
    vec3 r = reflect(-toEye, n);
    float rim = pow(1.0 - facing, 3.0);

    float along = (cell.y + 7.5) / 15.0;
    vec3 hue = mix(hueC.rgb, hueA.rgb, smoothstep(0.05, 0.6, along));
    hue = mix(hue, hueB.rgb, smoothstep(0.6, 1.0, along));

    // Metal, with light running through the strokes.
    vec3 col = hue * 0.42 + studio(r) * (0.7 + 0.5 * rim);
    float run = fract(stroke.x * 1.0 - time * 0.159950718);
    float pulse = exp(-run * 9.0) + 0.6 * exp(-fract(run + 0.5) * 14.0);
    float front = 1.0 - smoothstep(0.0, 0.45, stroke.y);
    float bevel = 1.0 - smoothstep(0.0, 0.3, abs(stroke.y - 0.5));
    col += hue * pulse * (front * 1.5 + bevel * 3.2);
    col += hue * bevel * (1.25 + kick * 1.9);
    col += hue * rim * 0.8;
    // Broken pieces glow from the inside.
    col = mix(col, hue * 0.9, min(burst, 1.0) * 0.55) + hue * min(burst, 1.0) * 0.8;

    vec3 paper = mix(hue * 0.72, ink.rgb, 0.12) * (0.62 + 0.5 * facing) + vec3(0.35) * pow(max(r.y, 0.0), 6.0);
    paper = mix(paper, vec3(1.0), clamp(pulse * 0.35 * front + kick * 0.3 * bevel, 0.0, 0.5));
    FRAGCOLOR = vec4(mix(col, paper, light), 1.0);
}
