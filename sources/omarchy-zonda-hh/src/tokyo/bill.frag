VARYING vec3 world;
VARYING vec3 turned;
VARYING vec3 own;
VARYING vec4 which;
VARYING float along;

@common
@street
@haze
@word
void MAIN()
{
    vec3 look = CAMERA_POSITION - world;
    float away = length(look), h = which.x, r_ = fract(h * 37.0), sort = step(0.35, r_) + step(0.85, r_), a = fwidth(own.x) + fwidth(own.y) + 1e-3;
    look /= away;
    vec3 tube = paint(h), other = paint(h + 0.27), c = mix(sky.rgb * 0.22, mix(sky.rgb, ink.rgb, 0.55), light);
    float live = fract(h * 311.0) > 0.86 ? 0.35 + 0.65 * step(0.18, hash(floor(time * 9.0) + floor(h * 900.0))) : 1.0;
    if (own.z > 0.5) {
        vec2 half_ = which.yz, e = half_ - abs(own.xy);
        float rim = min(e.x, e.y), cell = (half_.x * 2.0 - 1.2) / 106.0;
        vec2 m = own.xy / cell;
        float d = inside(m), wide_ = a / cell, letters = stroke(d, wide_), line_ = stroke(0.55 + wide_ * 0.3 - abs(d - 0.45), wide_), song = 0.72 + 0.65 * sung(m.x) + 0.35 * kick, halo = exp(-max(-d, 0.0) * 0.9);
        vec3 white = mix(tube, vec3(1.0), 0.55), bands = banded(tube, m.y);
        // Neon tubes along the letters, letters full of light, or dark ones on a field of it.
        if (sort < 0.5) c = c * 0.35 + (tube * (halo * 0.20 + letters * 0.10) + bands * letters * 0.45 + white * line_ * 1.05) * song * live;
        else if (sort < 1.5) c = c * 0.30 + (bands * letters * 1.45 + tube * halo * 0.20) * song * live;
        else { vec3 field = mix(tube, other, own.y / half_.y * 0.5 + 0.5) * (0.62 + 0.25 * bass) * live; c = mix(field, mix(sky.rgb * 0.03, vec3(1.0), step(0.5, light)), letters * 0.96); }
        // Bulbs run around it.
        float run = own.x + own.y, bulb = smoothstep(0.09 + a, 0.07, abs(rim - 0.20)) * mix(smoothstep(0.30, 0.20, abs(fract(run * 1.6) - 0.5)) * (0.35 + 0.65 * step(0.6, fract(run * 0.4 - time * 0.9))), 0.45, smoothstep(0.10, 0.35, a));
        c += mix(other, vec3(1.0), 0.35) * bulb * 1.3 * live;
        // By day the lamps say less.
        c *= mix(1.0, 0.86, light);
    } else c += tube * 0.40 * live;
    c = mix(c, heaven(vec3(-look.x, 0.05, -look.z)), smoothstep(135.0, 268.0, away) * 0.92);
    FRAGCOLOR = vec4(c, 1.0) * mist(along);
}
