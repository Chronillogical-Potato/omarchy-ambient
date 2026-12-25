VARYING vec3 world;
VARYING vec3 turned;
VARYING vec3 own;
VARYING vec3 which;
VARYING float along;

@common
@haze
vec3 paint_(float h) { return gas(pick(floor(fract(h * 13.7) * 4.0))); }
@word
void MAIN()
{
    vec3 look = CAMERA_POSITION - world, n = normalize(turned);
    float away = length(look), id = floor(which.y * 4.0 + 0.5) * 0.25, h = hash(id + 40.0), h2 = fract(h * 57.3), h3 = fract(h * 211.7), roof = own.z - own.y, turn_ = floor(which.x + 0.5);
    look /= away;
    vec3 tube = gas(pick(floor(h2 * 4.0))), base = mix(mix(sky.rgb, ink.rgb, 0.05) * (0.20 + 0.12 * h3) + 0.003, mix(sky.rgb, mix(vec3(0.62, 0.64, 0.68), tube, 0.12), 0.55) * (0.62 + 0.25 * h3), light);
    vec3 c = base * (sunshine() * max(dot(n, sun), 0.0) + shade(n)) * mix(1.6, 1.0, light);
    if (turn_ < 1.5) {
        float a = fwidth(own.y) + 1e-3, b = fwidth(own.x) + 1e-3;
        // Windows: offices with whole floors alight, homes with one here and there, each
        // with its lamp up on the ceiling and some with the blind half down.
        bool office = h > 0.45;
        vec2 cell = office ? vec2(1.5, 3.2) : vec2(2.3, 2.9), g = own.xy / cell + vec2(0.0, 0.5), i = floor(g), f = fract(g), w = max(fwidth(g), 1e-3);
        float far = smoothstep(0.35, 0.95, max(w.x, w.y));
        vec4 r = corners(i + vec2(floor(id * 5.0), floor(id * 11.0) + turn_ * 23.0));
        float floor_ = corners(vec2(floor(id * 3.0), i.y)).x, on = office ? step(0.46, floor_ * 0.75 + r.x * 0.35) : step(0.62, r.x), blind = office ? 0.84 : 0.84 - 0.40 * step(0.6, r.z) * r.y;
        vec2 from = vec2(office ? 0.07 : 0.16, 0.30), to = vec2(1.0 - from.x, blind), e = smoothstep(from - w * 0.5, from + w * 0.5, f) * smoothstep(to + w * 0.5, to - w * 0.5, f);
        // The edge of each floor stands out: a balcony, or a line of steel.
        float ledge = smoothstep(0.17 + w.y, 0.17, f.y) * (1.0 - far);
        c *= 1.0 + (office ? 0.5 : 0.9) * ledge;
        float pane = mix(e.x * e.y * on * (0.35 + 0.95 * f.y), office ? 0.22 : 0.13, far);
        vec3 warm = r.w > 0.86 ? mix(gas(pick(floor(r.y * 4.0))), vec3(1.0), 0.15) : mix(mix(hueD.rgb, vec3(1.0, 0.74, 0.42), 0.7), mix(hueC.rgb, vec3(0.70, 0.88, 1.0), 0.6), office ? step(0.45, h3) : step(0.7, r.w));
        c += warm * pane * (0.25 + 0.75 * r.y) * mix(which.z > 0.5 ? 0.42 : 0.62, 0.10, light);
        // By day, and where nobody is in, the glass shows the sky.
        c = mix(c, mix(sky.rgb * 0.10, sky.rgb * 0.45, light) + heaven(vec3(look.x, 0.25, look.z)) * mix(0.10, 0.25, light), e.x * e.y * (1.0 - on) * (1.0 - far) * 0.7);
        // The shops, at the height of the road.
        float shop = which.z < 0.5 ? smoothstep(3.4, 3.2, own.y) * smoothstep(-0.2, 0.0, own.y) : 0.0;
        if (shop > 0.0) { float u = own.x / 4.0 + id, v = own.y / 3.3; vec3 hue = paint_(floor(u) * 0.37 + h);
            // What each sells, in four letters over its window.
            float n = floor(fract(floor(u) * 0.618 + h) * 4.0), word = n < 0.5 ? 6.0 : n < 1.5 ? 9.0 : 15.0, l = clamp(fract(u) * 5.2 - 0.6, 0.0, 3.999), t = clamp((v - 0.735) / 0.25, 0.0, 1.0);
            float text = turn_ > 0.5 || which.z > 0.5 ? 0.0 : textureLod(words, vec2((mod(word, 8.0) + fract(world.z < 0.0 ? l : 3.999 - l)) / 8.0, 1.0 - (floor(word / 8.0) + (floor(world.z < 0.0 ? l : 3.999 - l) + 1.0 - t) * 0.25) * 0.5), log2(max(b * 115.0, 1.0))).r * step(0.735, v) * step(0.6, fract(u) * 5.2) * step(fract(u) * 5.2, 4.6);
            // One in four is Omarchy's.
            if (n > 2.5 && turn_ < 0.5 && which.z < 0.5) { vec2 m = vec2((fract(u) - 0.5) * 4.0 * sign(world.z) * -1.0, own.y - 2.86) / 0.0355; text = stroke(inside(m), (a + b) / 0.0355); }
            hue = mix(hue, mix(sky.rgb * 0.05, vec3(1.0), step(0.5, fract(h * 5.0 + floor(u) * 0.5))), text * 0.9);
            c = mix(c, hue * (step(0.72, v) * (0.75 + 0.3 * heard(fract(floor(u) * 0.29))) + 0.26 * step(v, 0.66) * smoothstep(0.02, 0.05, abs(fract(u * 2.0) - 0.5))) * mix(1.0, 0.7, light), shop * (1.0 - turn_ * 0.5) * 0.9); }
        // A wall of light on some fronts, that shows the music; others have a tube up each corner.
        if (which.z < 0.5 && h3 > 0.62 && own.y > 4.0 && roof > 2.0) {
            vec2 q = vec2(abs(own.x) - 5.2, abs(own.y - 11.0) - 4.6);
            float in_ = step(max(q.x, q.y), 0.0) * (1.0 - turn_);
            if (in_ > 0.0) {
                vec2 u = vec2(own.x / 10.4 + 0.5, (own.y - 6.4) / 9.2);
                float bar = floor(u.x * 16.0), level = heard(bar / 15.0), lit_ = step(u.y, 0.06 + 0.44 * level) * step(0.15, fract(u.x * 16.0)) * mix(step(0.25, fract(u.y * 22.0)), 0.7, smoothstep(0.02, 0.06, a));
                // The name of Omarchy on all of them, over the notes or on a slow tide of color.
                vec2 m = vec2(own.x * -sign(world.z), own.y - (h2 > 0.5 ? 13.4 : 11.0)) / 0.092;
                float d = inside(m), name_ = stroke(d, (a + b) / 0.092);
                vec3 screen = h2 > 0.5 ? mix(tube, gas(hueB.rgb), u.y) * (0.10 + 0.9 * lit_ * step(u.y, 0.50)) : tube * (0.07 + 0.04 * sin(own.y * 6.0 + time * 3.0)) + tube * exp(-max(-d, 0.0) * 0.7) * 0.25;
                screen = mix(screen, banded(tube, m.y) * (1.10 + 0.45 * sung(m.x) + 0.3 * kick), name_);
                c = mix(c, screen * mix(0.95, 0.75, light), 0.94);
            }
            c += tube * smoothstep(0.10 + a + b, 0.05, abs(max(q.x, q.y) - 0.15)) * (1.0 - turn_) * 0.9;
        }
        // Across the side of some towers, for who comes down the road.
        if (which.z > 0.5 && turn_ > 0.5 && h2 > 0.35 && roof > 1.0 && roof < 9.0 && own.z > 30.0) {
            vec2 m = vec2((own.x - 13.0) * sign(world.z) * -sign(turned.x), 5.0 - roof) / 0.225;
            float d = inside(m), wide_ = (a + b) / 0.225;
            c = mix(c, banded(tube, m.y) * (0.90 + 0.5 * sung(m.x) + 0.3 * kick), stroke(d, wide_) * 0.95) + tube * exp(-max(-d, 0.0) * 0.8) * 0.16 * step(-3.9, d);
        }
        // The light of the street comes up the walls, and there is a line under the roof.
        c += mix(gas(hueB.rgb), gas(hueA.rgb), h) * exp(-max(own.y + 4.0, 0.0) / 11.0) * mix(0.26, 0.05, light) * (0.7 + 0.6 * bass);
        c += tube * smoothstep(0.16 + a, 0.10, abs(roof - 0.5)) * step(0.35, h2) * mix(0.9, 0.5, light);
        // The red lamps on the corners of every tall house, that breathe through the night.
        if (which.z > 0.5) { vec2 q = vec2(abs(abs(own.x) - 11.0), roof - 1.5); c += mix(hueF.rgb, vec3(1.0, 0.08, 0.05), 0.6) * exp(-dot(q, q) * 0.9) * (0.5 + 0.5 * sin(time * 1.9 + id)) * mix(2.2, 0.8, light); }
    }
    c = mix(c, heaven(vec3(-look.x, 0.05, -look.z)), smoothstep(90.0, 262.0, away) * 0.92);
    FRAGCOLOR = vec4(c, 1.0) * mist(along);
}
