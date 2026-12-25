VARYING vec3 world;
VARYING vec3 turned;
VARYING vec4 own;
VARYING vec3 lamps;

@common
@norse
void MAIN()
{
    vec3 look = CAMERA_POSITION - world, n = normalize(turned);
    float away = length(look), x = world.x, id = own.w;
    look /= away;
    vec3 aurora = bow(shimmer(here.x + x, 0.0) + 0.35 + 0.25 * own.y), base = mix(sky.rgb * 0.16 + 0.003, mix(sky.rgb, vec3(0.10, 0.12, 0.16), 0.55), light);
    float near = 0.45 + 1.0 * exp(-pow((x - 14.0) / 40.0, 2.0)) + 1.2 * wave(x), level = heard(fract(id * 0.381966));
    vec3 glow = aurora * (0.35 + 0.5 * level) * near;
    if (own.z < 0.5) {
        // In the glass: the mark, a line of runes below it, and a light that goes down it.
        vec2 p = own.xy;
        float soft = fwidth(p.y) + fwidth(p.x) + 1e-5, rim = min(min(0.20 - abs(p.x), p.y), 0.93 + p.x * 0.35 - p.y);
        float line_ = smoothstep(0.0045 + soft, 0.0035, abs(rim - 0.018));
        vec2 e = (p - vec2(0.0, 0.70)) / 0.0165;
        float mark = max(abs(e.x), abs(e.y)) < 12.0 ? smoothstep(-0.1 - soft * 30.0, 0.1 + soft * 30.0, (0.5 - texture(outline, (e + 12.5) / 25.0).r) * 8.0) : 0.0;
        float cut = abs(p.x) < 0.036 && p.y > 0.07 && p.y < 0.50 ? texture(runes, vec2(-p.y * 0.56 + id * 0.2, 0.5 + p.x / 0.072)).r : 0.0;
        float scan = fract(p.y * 0.8 + time * 0.22 + id * 0.37), pass = pow(scan, 10.0) * smoothstep(1.0, 0.97, scan);
        glow = aurora * (line_ * 0.45 + cut * (0.55 + 1.2 * level + pass) + mark * (0.60 + 1.0 * heard(own.y) + 0.5 * kick + pass) + 0.10 * pass + 0.03) * near;
    }
    FRAGCOLOR = vec4(seen_(base, n, look, away, lamps * 0.5, aurora * 0.4, 1.2, glow), 1.0);
}
