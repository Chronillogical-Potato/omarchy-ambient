VARYING vec3 world;
VARYING vec3 face;
VARYING vec3 hue;
VARYING float lit;
VARYING float ahead;
VARYING float edge;
VARYING vec2 tile;

// The far end is a light on dark themes and open sky once the walls are gone.
vec3 distant(vec3 col, float ahead)
{
    float far = smoothstep(350.0, (rings * pitch - 60.0), ahead);
    vec3 end = mix(sky.rgb * 0.7 + mix(hueA.rgb, hueB.rgb, 0.35) * 0.95, sky.rgb, max(light, open * 0.85));
    return mix(col, end, far * far * (1.0 - open * 0.6));
}

void MAIN()
{
    vec3 n = normalize(face);
    vec3 toEye = normalize(CAMERA_POSITION - world);
    float facing = max(dot(n, toEye), 0.0);
    float rim = pow(1.0 - facing, 4.0);
    // Dark glass that catches the light at the end of the tunnel.
    float glare = pow(max(dot(reflect(-toEye, n), vec3(0.0, 0.0, -1.0)), 0.0), 9.0);
    vec3 end = mix(hueA.rgb, hueB.rgb, 0.35);
    vec3 col = sky.rgb * 0.32 + hue * (0.02 + 0.08 * facing) + end * glare * 0.42 + hue * rim * 0.12;
    // Neon tubes around a dimmer pane.
    vec2 q = abs(tile - 0.5) * 2.0;
    float tube = smoothstep(0.70, 0.94, max(q.x, q.y));
    float core = 0.32 + 0.24 * (1.0 - length(q) * 0.7);
    col += hue * edge * mix(core, 1.9, tube) * smoothstep(-30.0, 170.0, ahead + 60.0);
    col += hue * tube * 0.07;
    vec3 paper = mix(sky.rgb, ink.rgb, 0.05 + 0.12 * (1.0 - facing));
    paper = mix(paper, hue * (0.72 + 0.25 * facing) + 0.22 * (1.0 - tube), clamp(edge, 0.0, 1.0));
    FRAGCOLOR = vec4(distant(mix(col, paper, light), ahead), 1.0);
}
