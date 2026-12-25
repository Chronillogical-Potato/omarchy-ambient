VARYING vec3 world;
VARYING vec3 turned;
VARYING vec3 own;
VARYING vec4 which;

@common
@street
@word
void MAIN()
{
    vec3 look = CAMERA_POSITION - world;
    float away = length(look), h = which.x, h2 = fract(h * 77.1), h3 = fract(h * 391.0);
    look /= away;
    vec3 tube = paint(h), other = paint(h + 0.31), c = mix(sky.rgb * 0.30, mix(sky.rgb, ink.rgb, 0.5), light);
    // A few of them have had their best days.
    float live = h3 > 0.90 ? 0.25 + 0.75 * step(0.25, hash(floor(time * 11.0) + floor(h * 512.0))) : 1.0, power_ = live * mix(1.0, 0.8, light) * (0.85 + 0.35 * heard(h2));
    if (own.z > 0.5) {
        vec2 m = own.xy * which.wz, d = min(m, which.wz - m);
        float rim = min(d.x, d.y), a = fwidth(m.x) + fwidth(m.y) + 1e-3;
        // Four characters at most, one over the other, from an alphabet of sixteen words.
        float word = floor(h2 * 16.0), row = floor(word / 8.0);
        vec2 q = vec2(own.x * 1.12 - 0.06, own.y * 1.06 - 0.03), uv = vec2((mod(word, 8.0) + clamp(q.x, 0.02, 0.98)) / 8.0, 1.0 - (row + 1.0 - clamp(q.y, 0.005, 0.995)) / 2.0);
        float text = texture(words, uv).r;
        text = mix(text, 0.34, smoothstep(0.25, 0.70, a));
        // Every third one is Omarchy's, its name written down the sign.
        bool ours = fract(h * 53.7) < 0.34;
        float cell = min(which.z / 113.0, which.w / 25.0);
        vec2 at = (m - which.wz * 0.5) / cell;
        if (ours) text = stroke(inside_down(at), a / cell);
        // Light on dark, or dark on light.
        vec3 lit_ = h > 0.55 ? mix(tube * 0.95, mix(tube * 0.03, vec3(0.01), 0.5), text) : mix(tube * 0.05 + c * 0.6, mix(other, vec3(1.0), 0.45) * 1.25, text);
        if (ours) lit_ = mix(tube * 0.06 + c * 0.5, banded(tube, at.y > 31.0 ? at.y - 43.5 : at.x) * (1.0 + 0.5 * sung(-at.y)), text);
        c = lit_ * power_ + c * 0.1;
        c += tube * smoothstep(0.05 + a, 0.03, abs(rim - 0.10)) * (h > 0.55 && !ours ? 0.0 : 1.3) * power_;
        c *= 0.86 + 0.14 * mix(sin(m.y * 90.0), 0.0, smoothstep(0.01, 0.04, a));
    } else c += tube * 0.55 * power_;
    c = mix(c, heaven(vec3(-look.x, 0.05, -look.z)), smoothstep(130.0, 265.0, away) * 0.92);
    FRAGCOLOR = vec4(c, 1.0);
}
