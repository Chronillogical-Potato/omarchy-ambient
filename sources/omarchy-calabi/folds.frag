VARYING vec3 at;
VARYING vec3 out_;
VARYING vec2 place;
VARYING float wall;
VARYING float back;
VARYING float pane;
VARYING float open_;
VARYING float pulse;
VARYING float which;
VARYING float loud;
VARYING vec3 own;
VARYING vec3 across;
VARYING vec3 next;

// The theme's colors in a circle, as deep as they go.
vec3 deep_(vec3 c) { float low = min(c.r, min(c.g, c.b)), high = max(c.r, max(c.g, c.b)); return mix(max(c - low * 0.80, 0.0) * high / max(high - low * 0.80, 0.05), c * 0.96, light * 0.35); }
vec3 raw(int n) { return n < 3 ? (n == 0 ? hueR.rgb : n == 1 ? hueY.rgb : hueG.rgb) : n == 3 ? hueC.rgb : n == 4 ? hueB.rgb : n == 5 ? hueM.rgb : hueR.rgb; }
vec3 hue_(float n) { n = mod(n + first, 6.0); int i = int(n); return deep_(mix(raw(i), raw(i + 1), smoothstep(0.3, 0.7, n - float(i)))); }
float cube(float x) { return x * x * x; }
void MAIN()
{
    if (pane > 0.5 && open_ < 0.02) discard;
    vec3 N = normalize(out_), V = normalize(CAMERA_POSITION - at), L = normalize(vec3(-0.45, 0.75, 0.60)), M = normalize(vec3(0.8, -0.2, 0.5));
    if (dot(N, V) < 0.0) N = -N;
    float ndv = clamp(dot(N, V), 0.0, 1.0), rim = cube(1.0 - ndv), day = max(dot(N, L), 0.0), fill = max(dot(N, M), 0.0);
    vec3 R = reflect(-V, N); float shine = pow(max(dot(R, L), 0.0), 48.0), soft = pow(max(dot(R, M), 0.0), 9.0);
    // Deep in the folds there is less light.
    float ao = mix(1.0, smoothstep(0.15, 1.25, length(at) / big), open_ * 0.75);
    // How far it is from where its lines end, in cells.
    float line = (texture(outline, place / 3.3333333 + 0.5).r - 0.5) * 8.0, edge = smoothstep(-0.20, -0.08, line) * (1.0 - wall);
    vec3 base = own, other = across, c, paper;
    vec3 hot = mix(base, vec3(1.0), 0.6);
    if (pane > 0.5) {               // Between its lines, the same but deep, and the mark has its shadow on it.
        float dim = 0.55 + 0.45 * smoothstep(0.0, 0.7, line);
        c = (other * (0.07 + 0.20 * day + 0.10 * fill) * ao + other * rim * 0.55 + shine * 0.5 + other * loud * 0.25) * dim;
        paper = mix(other, sky.rgb, 0.72) * (0.62 + 0.42 * day) * mix(0.7, 1.0, ao) * mix(dim, 1.0, 0.4);
    } else if (stuff < 0.5) {       // Enamel: a color on each side, gold where it is cut.
        c = base * (0.22 + 0.85 * day + 0.25 * fill) * ao + base * loud * 0.5 + shine * 0.9 + rim * other * 0.7;
        paper = base * (0.55 + 0.5 * day) * mix(0.6, 1.0, ao) + shine * 0.5;
    } else if (stuff < 1.5) {       // Metal, with the room in it.
        float band = smoothstep(-0.15, 0.25, R.y + 0.3 * sin(R.x * 3.0)); vec3 room = mix(other * 0.10, mix(base, vec3(1.0), 0.45), band);
        c = room * mix(0.35, 1.05, ao) + base * loud * 0.45 + shine * 1.8 + soft * other * 0.8;
        paper = mix(base * 0.35, mix(base, vec3(1.0), 0.35), band) * mix(0.6, 1.0, ao) + shine;
    } else if (stuff < 2.5) {       // A film of oil: its color is that of the angle.
        vec3 film = hue_(which + 3.4 * ndv + place.y * 0.6 + time * 0.08);
        c = film * (0.40 + 0.55 * day + 0.35 * fill) * mix(0.5, 1.0, ao) + film * loud * 0.4 + mix(film, vec3(1.0), 0.5) * rim * 1.0 + shine * 1.4;
        paper = film * (0.62 + 0.42 * day) * mix(0.65, 1.0, ao) + shine * 0.6;
    } else {                        // Dark, with light in its borders.
        c = mix(sky.rgb * 0.5, base, 0.16) * (0.4 + 0.8 * day) * ao + base * (0.10 + 1.2 * loud) + rim * base * 1.1 + shine * 0.6;
        c += hot * edge * (0.75 + 0.9 * kick + loud);
        paper = mix(mix(sky.rgb, base, 0.75), ink.rgb, 0.25 * (1.0 - day)) * mix(0.7, 1.0, ao); paper = mix(paper, ink.rgb, edge * 0.8);
    }
    if (pane < 0.5) {
        vec3 side = mix(next, vec3(1.0), 0.30) * (0.55 + 0.5 * day + 0.3 * loud + 0.25 * kick) * mix(0.6, 1.0, ao);
        c = mix(c, side, max(wall, edge * 0.35)); paper = mix(paper, mix(next, ink.rgb, 0.45), max(wall, edge * 0.35));
    }
    c = mix(c, paper, light);
    // Click, and when it is one again.
    c = mix(c, mix(base, vec3(1.0), 0.25) * mix(1.4, 1.0, light), clamp(pulse * 0.6, 0.0, 1.0) * (1.0 - 0.6 * pane));
    if (flash > 0.0) c = mix(c, mix(hue_(1.0), vec3(1.0), 0.75) * mix(1.9, 1.05, light), flash);
    FRAGCOLOR = vec4(c, 1.0);
}
