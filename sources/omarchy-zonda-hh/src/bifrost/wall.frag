VARYING vec3 world;
VARYING vec3 turned;
VARYING vec2 at;
VARYING vec3 lamps;

@common
// The rail: the side of a long ship, planks lapped over each other and a row of round
// shields along it, each painted its own way.
void MAIN()
{
    vec3 look = CAMERA_POSITION - world, n = normalize(turned);
    float away = length(look), along = here.x + at.x, deep = world.y - middle(at.x).y, tall = abs(deep), side = abs(at.y);
    look /= away;
    if (dot(n, look) < 0.0) n = -n;
    float ax = fwidth(along) + 1e-4, ay = fwidth(tall) + 1e-4, inner = max(step(side, 7.32), step(deep, -0.01) * 0.6);
    // Tarred oak: the grain runs along it.
    float grain = mix(0.5, lapnoise(vec2(along * 1.5, tall * 38.0), 9216.0), smoothstep(0.03, 0.008, ay));
    vec3 oak = mix(mix(vec3(0.050, 0.028, 0.016), vec3(0.115, 0.066, 0.036), grain), mix(vec3(0.20, 0.13, 0.08), vec3(0.36, 0.25, 0.16), grain), light);
    oak = mix(oak, oak * (0.6 + 1.2 * sky.rgb) + sky.rgb * 0.05, 0.5);
    float plank = fract(tall / 0.23), lap_ = smoothstep(0.0, 0.10 + ay * 3.0, plank);
    vec3 base = oak * mix(0.35, 1.0, lap_);
    n = normalize(n + vec3(0.0, -0.25 * (1.0 - lap_), 0.0));
    vec3 glow = vec3(0.0);
    float met = 0.0;
    if (inner > 0.0) {
        // The shields, one every 0.8 m; far off only their mean color is left.
        const float EACH = 0.8;
        float id = mod(floor(along / EACH), LAP / EACH), far = smoothstep(0.12, 0.40, ax), h = hash(id + 0.5), h2 = fract(h * 57.31), h3 = fract(h * 311.7);
        vec2 p = vec2((fract(along / EACH) - 0.5) * EACH, tall - 0.52);
        float r = length(p), a = atan(p.y, p.x), e = max(ax, ay);
        vec3 one = gas(pick(floor(h2 * 4.0))), two = mix(mix(sky.rgb, ink.rgb, 0.75), vec3(0.75, 0.70, 0.60), 0.4);
        // Thirds, six arms that turn, halves, a band, or a ring.
        float how = fract(h * 7.0) * 5.0, field = how < 1.0 ? sin(a * 3.0) * 0.4 : how < 2.0 ? sin(a * 6.0 + r * 11.0) * 0.4 : how < 3.0 ? p.x * sin(h3 * 6.0) + p.y * cos(h3 * 6.0) : how < 4.0 ? abs(p.y) - 0.13 : abs(r - 0.21) - 0.05;
        float paint_ = smoothstep(-e * 2.0 - 0.01, e * 2.0 + 0.01, how < 1.0 ? field * r * 2.0 : how < 2.0 ? field * r : field);
        vec3 board = mix(one * mix(0.20, 0.42, light), two * mix(0.26, 0.62, light), paint_) * (0.72 + 0.28 * smoothstep(0.02, 0.05, abs(fract(p.x * 9.0 + 0.5) - 0.5)));
        float disc = smoothstep(0.375 + e, 0.375, r), rim = smoothstep(e + 0.030, 0.018, abs(r - 0.355)), boss = smoothstep(0.100 + e, 0.100, r);
        vec3 iron = mix(vec3(0.16, 0.17, 0.19), vec3(0.42, 0.43, 0.45), light) + one * 0.05;
        met = max(rim, boss) * disc;
        board = mix(board, iron, met);
        // Bent out toward the road, with a knob in the middle.
        vec3 out_ = vec3(p.x, p.y, 0.0) * (r < 0.10 ? 9.0 : 0.7) * disc;
        n = normalize(n + out_ * (1.0 - far));
        vec3 mean = mix(gas(pick(floor(along / 24.0))) * mix(0.10, 0.25, light), base, 0.45);
        base = mix(mix(base, board, disc), mean, far);
        base *= mix(1.0 - 0.6 * smoothstep(0.03, 0.0, abs(r - 0.39)), 1.0, far);
        // The music comes through the gaps between them.
        float level = heard(clamp(abs(at.x) / 60.0, 0.0, 1.0));
        glow += bow(shimmer(along, 0.0) + 0.2) * mix((1.0 - disc) * smoothstep(0.52, 0.38, r), 0.18, far) * (0.12 + 1.5 * level + 1.4 * wave(at.x)) * step(tall, 0.92);
        glow += one * rim * (1.0 - far) * (0.05 + 0.7 * level * h3);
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
