VARYING vec3 world;
VARYING vec3 face;

// Light spreading over the board from the last presses.
float ripple(vec4 p, vec2 at)
{
    float age = time - p.z;
    if (age < 0.0 || age > 4.0) return 0.0;
    float d = distance(at, p.xy) - age * 92.0;
    return p.w * exp(-d * d * 0.006) * exp(-age * 1.1);
}
float ripples(vec2 at)
{
    return ripple(press0, at) + ripple(press1, at) + ripple(press2, at) + ripple(press3, at) + ripple(press4, at) + ripple(press5, at);
}
vec3 rainbow(vec2 at)
{
    float t = fract(at.x / 300.0 + at.y / 400.0 - time * 0.049974652) * 4.0;
    vec3 c = mix(hueA.rgb, hueC.rgb, smoothstep(0.0, 1.0, t));
    c = mix(c, hueB.rgb, smoothstep(1.0, 2.0, t));
    c = mix(c, hueD.rgb, smoothstep(2.0, 3.0, t));
    return mix(c, hueA.rgb, smoothstep(3.0, 4.0, t));
}

void MAIN()
{
    vec2 at = world.xz;
    vec3 hue = rainbow(at);
    float wave = ripples(at);
    vec3 body = mix(sky.rgb * 0.5, mix(sky.rgb, ink.rgb, 0.12), light);
    vec3 col;
    float spread = 0.5 + 0.5 * sin(at.x * 0.035 - time * 6.0);
    if (face.y > 0.5) {
        col = body * 0.5 + hue * (0.45 + wave * 2.2 + cheer * 0.45 * spread + kick * 0.45 * exp(-abs(at.x) * 0.009)) * mix(1.0, 0.7, light);
    } else {
        // A strip of light around the case.
        float strip = smoothstep(1.3, 0.5, abs(world.y + 7.0));
        col = body * (0.7 + 0.3 * face.z) + hue * strip * (1.0 + wave * 2.0 + cheer * 0.9 * spread + kick * 1.1 * exp(-abs(at.x) * 0.008));
        col = mix(col, mix(body * 0.9, hue, strip * 0.9), light);
    }
    FRAGCOLOR = vec4(col, 1.0);
}
