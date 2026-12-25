VARYING vec3 world;
VARYING vec3 turned;
VARYING vec3 own;
VARYING vec3 which;
VARYING vec3 lamps;
VARYING float along;

@common
@haze
void MAIN()
{
    vec3 look = CAMERA_POSITION - world, n = normalize(cross(dFdx(world), dFdy(world)));
    float away = length(look), kind = floor(which.x + 0.5), side = abs(own.z), a = fwidth(own.y) + fwidth(own.z) + 1e-3;
    look /= away;
    if (dot(n, look) < 0.0) n = -n;
    vec3 red = mix(hueF.rgb, vec3(0.92, 0.12, 0.04), 0.55), gas_ = gas(mix(hueF.rgb, hueD.rgb, 0.15));
    vec3 base = kind > 0.5 ? mix(sky.rgb * 0.2 + 0.004, vec3(0.06), light) : red * mix(0.30, 0.75, light), r = reflect(-look, n);
    float near = 0.55 + 0.9 * exp(-abs(world.x) / 45.0) + 0.8 * wave(world.x) + 0.4 * kick;
    vec3 c = lit(base, n, lamps * 1.3) + heaven(vec3(r.x, abs(r.y), r.z)) * (0.06 + 0.4 * pow(1.0 - max(dot(n, look), 0.0), 4.0));
    if (kind < 0.5) c += red * 0.16 * near * (1.0 - light);
    if (kind > 1.5) {
        // The tablet between the beams bears the mark.
        vec2 m = vec2(own.z * (look.x < 0.0 ? 1.0 : -1.0), own.y - 9.75) / 0.066;
        float mark = smoothstep(-0.15, 0.15, (0.5 - texture(outline, (m + 12.5) / 25.0).r) * 8.0) * step(max(abs(m.x), abs(m.y)), 12.0), rim = min(0.95 - side, 1.0 - abs(own.y - 9.75));
        c = mix(sky.rgb * 0.12, vec3(0.05), light) + gas(hueD.rgb) * (mark * 1.25 + smoothstep(0.04 + a, 0.02, abs(rim - 0.05))) * near;
    }
    // Tubes under the beams and around the feet.
    float roof = 10.6 + 1.15 * pow(side / 12.0, 2.6), line_ = max(smoothstep(0.05 + a, 0.03, abs(own.y - roof - 0.06)) * step(side, 12.1) * step(10.4, own.y), max(smoothstep(0.05 + a, 0.03, abs(own.y - 8.16)) * step(side, 11.2), smoothstep(0.07 + a, 0.04, abs(own.y + 1.2) - 0.03) * step(own.y, 0.0)));
    c += mix(gas_, vec3(1.0), 0.25) * line_ * 1.5 * near * step(kind, 1.5) * mix(1.0, 0.7, light);
    c = mix(c, heaven(vec3(-look.x, 0.05, -look.z)), smoothstep(130.0, 262.0, away));
    FRAGCOLOR = vec4(c, 1.0) * mist(along);
}
