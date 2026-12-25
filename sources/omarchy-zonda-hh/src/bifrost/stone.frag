VARYING vec3 world;
VARYING vec3 turned;
VARYING vec4 own;
VARYING vec3 lamps;

@common
@norse
void MAIN()
{
    vec3 look = CAMERA_POSITION - world, n = normalize(turned), glow = vec3(0.0);
    float away = length(look), x = world.x, id = own.w, wet = 0.15;
    look /= away;
    vec2 q = world.zy + vec2(id * 7.0, 0.0);
    float grit = noise(q * 2.1 + world.x * 0.7) * 0.6 + noise(q * 7.3 + here.x * 0.0) * 0.4;
    vec3 slate = mix(mix(sky.rgb, ink.rgb, 0.22) * 0.34 + 0.012, mix(vec3(0.42, 0.44, 0.48), sky.rgb, 0.35) * 0.85, light), base = slate * (0.55 + 0.75 * grit);
    vec3 aurora = bow(shimmer(here.x + x, 0.0) + 0.35);
    if (own.z > 0.5) {
        // Snow lies where the rock is flat.
        base = mix(base * 0.7, mix(mix(sky.rgb, ink.rgb, 0.65) * 0.55, vec3(0.92, 0.95, 0.98), light), smoothstep(0.35, 0.75, n.y + 0.4 * (grit - 0.5)));
    } else {
        // A serpent that runs around the stone with runes along its back, and the mark inside it.
        vec2 p = vec2((own.x - 0.5) * 0.52, own.y - 0.48);
        vec2 b = abs(p + vec2(0.0, 0.02)) - vec2(0.145, 0.335) + 0.11;
        float d = length(max(b, 0.0)) + min(max(b.x, b.y), 0.0) - 0.11, soft = fwidth(p.y) + fwidth(p.x) + 1e-5;
        float lines = smoothstep(soft + 0.0035, 0.0025, abs(abs(d) - 0.036));
        // How far around it: the straight sides and the ends.
        float a = atan(p.x, p.y), around = (abs(p.y) < 0.24 ? 0.0 : 0.0) + a / 6.2831853;
        float along_ = p.x > 0.0 ? 0.36 - p.y : 1.08 + p.y;
        float cut = abs(d) < 0.026 && abs(p.y) < 0.30 ? texture(runes, vec2(along_ * 0.55 + id * 0.17, 0.5 - (p.x > 0.0 ? -d : -d) / 0.052)).r : 0.0;
        vec2 e = vec2(own.x > 0.5 ? p.x : p.x, p.y - 0.02) / 0.0125;
        // The place of the mark, 15 cells wide, upright on both faces.
        float mark = (0.5 - texture(outline, (e + 12.5) / 25.0).r) * 8.0, inside = max(abs(e.x), abs(e.y)) < 12.0 ? smoothstep(-0.1 - soft * 40.0, 0.1 + soft * 40.0, mark) : 0.0;
        float near = 0.35 + 1.0 * exp(-pow((x - 14.0) / 40.0, 2.0)) + 1.2 * wave(x), level = heard(fract(id * 0.381966));
        base *= 1.0 - 0.6 * max(max(lines, cut), inside);
        glow = (aurora * (lines * 0.8 + cut * (0.9 + 1.4 * level)) + mix(aurora, tint((here.x + x) / GATE), 0.6) * inside * (0.55 + 1.2 * heard(own.y) + 0.5 * kick)) * near;
        // Lichen at its foot.
        base = mix(base, hueE.rgb * mix(0.10, 0.30, light), smoothstep(0.55, 0.75, grit) * smoothstep(0.35, 0.0, own.y) * 0.6);
    }
    FRAGCOLOR = vec4(seen_(base, n, look, away, lamps, aurora, wet, glow), 1.0);
}
