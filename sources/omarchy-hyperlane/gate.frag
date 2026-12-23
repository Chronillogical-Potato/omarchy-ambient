VARYING vec3 world;
VARYING vec3 face;
VARYING vec3 hue;
VARYING vec2 stroke;
VARYING float ahead;
VARYING float near;

void MAIN()
{
    vec3 n = normalize(face);
    vec3 toEye = normalize(CAMERA_POSITION - world);
    float facing = max(dot(n, toEye), 0.0);
    vec3 r = reflect(-toEye, n);
    float front = 1.0 - smoothstep(0.0, 0.45, stroke.y);
    float bevel = 1.0 - smoothstep(0.0, 0.3, abs(stroke.y - 0.5));
    float run = exp(-fract(stroke.x * 2.0 - time * 0.699963440) * 6.0);
    vec3 col = hue * (0.42 + 0.45 * facing) + mix(hueC.rgb, hueB.rgb, r.y * 0.5 + 0.5) * pow(1.0 - facing, 2.0) * 0.8;
    col += hue * run * (front * 1.3 + bevel * 2.4) + hue * bevel * 1.5;
    float hot = ahead - shot;
    float gateHit = exp(-hot * hot * 0.00005) * smoothstep(0.0, 260.0, shot);
    float gateBeat = exp(-hot * hot * 0.000012) * smoothstep(0.0, 140.0, ahead);
    col += hue * gateHit * 0.55 + hue * (flash * 0.15 + kick * (0.15 + bevel * 0.50) * gateBeat);
    // Going by the lens it fills the picture for a moment: not a flash of light.
    col *= mix(0.65, 1.0, smoothstep(10.0, 220.0, ahead));
    vec3 paper = hue * (0.6 + 0.45 * facing) + vec3(run * front * 0.25);
    col = mix(col, paper, light);
    // Drawn in out of the glare rather than popping into view.
    float far = smoothstep(700.0, 1650.0, ahead);
    vec3 end = mix(sky.rgb * 0.7 + mix(hueA.rgb, hueB.rgb, 0.35) * 0.95, sky.rgb, max(light, open * 0.85));
    FRAGCOLOR = vec4(mix(col, end, far), 1.0);
}
