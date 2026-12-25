VARYING vec3 world;
VARYING vec3 turned;
VARYING vec3 own;   // around, meters along, how far to the head
VARYING vec3 lamps;

@common
// Jormungand, who lies around the world: one coil of him goes over the road every 512 m,
// and between them his back rises out of the deep beside it.
vec3 coil(int i, float t, float from)
{
    if (i < 2) {
        float a = mix(-0.75, 3.8916, t), s = i == 0 ? 1.0 : -1.0;
        return vec3(from + 11.0 * cos(a) + sin(time * 0.35 + t * 6.0) * 0.5, -3.5 + sin(a) * (18.0 + 0.7 * sin(time * 0.4)), s * cos(a) * 19.5);
    }
    // Three loops, and then the neck with the head on it.
    float s = i == 2 ? 1.0 : -1.0, l = min(t / 0.82, 1.0), n = max(t - 0.82, 0.0) / 0.18, a = l * 18.85 - 1.5708;
    vec3 p = vec3(from - 60.0 + 96.0 * l, -7.5 + 9.5 * sin(a), s * (23.0 + 3.0 * cos(a * 0.5)));
    // The last loop ends low; from there he rises and looks back at the road.
    p += vec3(4.0 * sin(n * 1.9) , 26.0 * sin(n * 1.45), -s * 9.0 * n * n * n);
    p.y += sin(time * 0.6 + t * 8.0) * 0.5;
    return p;
}
void MAIN()
{
    int i = INSTANCE_INDEX;
    float t = VERTEX.y, a = VERTEX.x * 6.2831853, e = 0.006;
    bool over = i < 2;
    // Two coils over the road, ahead and behind, and three stretches of his back.
    float j = over ? floor(here.x / 512.0) + float(i) : floor(here.x / 256.0 + 0.5) + float(i - 3), at_ = over ? j * 512.0 + 256.0 : j * 256.0;
    int which = (over ? 0 : 2) + (mod(j, 2.0) < 0.5 ? 0 : 1);
    float from = at_ - here.x;
    vec3 c = coil(which, t, from), d = normalize(coil(which, min(t + e, 1.0), from) - coil(which, max(t - e, 0.0), from));
    vec3 s = normalize(cross(d, vec3(0.0, 0.31, 0.95))), u = cross(s, d);
    float head = over ? 0.0 : smoothstep(0.925, 0.95, t), thick = over ? 1.9 + 0.12 * sin(t * 40.0 - time * 1.5) : 1.75 * smoothstep(-0.02, 0.35, t) * mix(1.0, 0.62, smoothstep(0.80, 0.92, t));
    thick *= 1.0 + 0.05 * bass;
    // The head: wide at the jaws, round at the end.
    float h = clamp((t - 0.925) / 0.075, 0.0, 1.0);
    if (!over) thick = mix(thick, 1.10 + 0.75 * sin(min(h * 3.4, 1.0) * 1.9) - 0.75 * h, head) * sqrt(max(1.0 - pow(h, 9.0), 0.0));
    vec3 r = s * cos(a) + u * sin(a) * mix(1.0, 0.72, head);
    vec2 m = middle(c.x);
    world = c + r * thick + vec3(0.0, m.y, m.x);
    turned = normalize(s * cos(a) + u * sin(a));
    own = vec3(VERTEX.x, t * (over ? 86.0 : 150.0), head);
    lamps = neon(world, turned) * 1.5;
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
