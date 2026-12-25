VARYING vec3 world;
VARYING vec3 turned;
VARYING vec2 at;
VARYING vec3 lamps;

@common
// The rail: smooth panels, with the notes on them as fins of the northern light.
void MAIN()
{
    vec3 look = CAMERA_POSITION - world, n = normalize(turned);
    float away = length(look), along = here.x + at.x, deep = world.y - middle(at.x).y, tall = abs(deep), side = abs(at.y);
    look /= away;
    if (dot(n, look) < 0.0) n = -n;
    float ax = fwidth(along) + 1e-4, ay = fwidth(tall) + 1e-4, inner = max(step(side, 7.32), step(deep, -0.01) * 0.6);
    float seam = smoothstep(0.012 + ax, 0.010, abs(fract(along / 3.2) - 0.5) * 3.2) * smoothstep(0.30, 0.08, ax);
    vec3 base = mix(sky.rgb * 0.26 + ink.rgb * 0.010, mix(vec3(0.30, 0.33, 0.38), sky.rgb, 0.18), light) * (1.0 - 0.6 * seam);
    vec3 glow = vec3(0.0);
    float met = 0.35;
    if (inner > 0.0) {
        // One fin every 0.4 m, as high as its note; far off only their mean light is left.
        const float EACH = 0.4;
        float id = mod(floor(along / EACH), 16.0), far = smoothstep(0.10, 0.30, ax), x = abs(fract(along / EACH) - 0.5) * EACH;
        float level = heard((id < 8.0 ? id : 15.0 - id) / 7.0), high = 0.10 + 0.62 * level + 0.25 * wave(at.x);
        float fin = mix(smoothstep(0.050 + ax, 0.050 - ax, x), 0.25, far), up = tall - 0.14;
        float ray = smoothstep(0.0, 0.02 + ay, up) * exp(-max(up, 0.0) / (0.10 + high * 0.55)) * smoothstep(0.90, 0.60, tall);
        glow += bow(shimmer(along, 0.0) + 0.16 + 0.30 * tall) * fin * ray * (0.55 + 0.9 * level + 0.9 * wave(at.x) + 0.3 * nitro) * inner;
        // A thin line under them.
        glow += bow(shimmer(along, 0.0) + 0.16) * smoothstep(0.012 + ay, 0.008, abs(tall - 0.12)) * 0.6 * inner;
    }
    vec3 col = lit(base, n, lamps * 1.25), r = reflect(-look, n);
    col += heaven(vec3(r.x, abs(r.y), r.z)) * (0.22 * pow(1.0 - max(dot(n, look), 0.0), 4.0) + 0.35 * met);
    // The light of the bridge runs over its top edge.
    float near = min(2.4, 0.42 + 0.9 * exp(-at.x * at.x / 420.0) + 1.2 * wave(at.x) + 0.45 * nitro);
    vec3 brim = bow(shimmer(along, 0.0) + 0.10);
    float top = smoothstep(0.915, 0.93, tall);
    glow += brim * (top * 0.9 + exp(-abs(tall - 0.93) * 16.0) * 0.22) * near * max(inner, 0.4);
    // Arrows on the outside of a bend, that light up as the car leans into it.
    float turn_ = curve * sign(-at.y), v = fract((along + abs(tall - 0.52) * 1.6) / 2.4 - time * 1.6);
    glow += gas(hueD.rgb) * smoothstep(0.55, 0.62, v) * smoothstep(1.0, 0.93, v) * step(abs(tall - 0.52), 0.15) * smoothstep(0.0030, 0.0075, turn_) * inner * smoothstep(60.0, 10.0, abs(at.x));
    float strong = max(glow.r, max(glow.g, glow.b));
    col = mix(col + glow, mix(col, glow / max(strong, 1e-3) * 0.8, clamp(strong, 0.0, 0.9)), light);
    col = mix(col, heaven(vec3(-look.x, 0.03, -look.z)), smoothstep(110.0, 255.0, away));
    FRAGCOLOR = vec4(col, 1.0);
}
