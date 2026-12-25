VARYING vec3 world;
VARYING vec3 turned;
VARYING vec3 own;   // around, along, which one
VARYING vec3 lamps;

@common
// The stem of a ship on each side, every 48 m, that leans over the road and winds into a
// coil with a serpent's head in it, as the one from Oseberg does.
vec2 stem(float t)
{
    if (t < 0.52) { float q = t / 0.52; return vec2(1.5 * sin(q * 3.1416) + 0.1 * q, -5.0 + 13.4 * q); }
    float w = (t - 0.52) / 0.48, a = w * 9.6, r = 2.05 * (1.0 - 0.80 * pow(w, 0.85));
    return vec2(0.1 - 2.05 + cos(a) * r, 8.4 + sin(a) * r);
}
void MAIN()
{
    int i = INSTANCE_INDEX;
    float side = (i & 1) == 0 ? 1.0 : -1.0, k = floor(here.x / 48.0) + float(i / 2) - 5.0, x = k * 48.0 + 24.0 - here.x;
    float t = VERTEX.y, a = VERTEX.x * 6.2831853, e = 0.004, head = smoothstep(0.90, 0.94, t);
    vec2 c = stem(t), d = normalize(stem(min(t + e, 1.0)) - stem(max(t - e, 0.0))), across = vec2(d.y, -d.x);
    // A plank set on edge: deep in the plane it bends in, thin across it.
    float thick = mix(0.62, 0.17, smoothstep(0.0, 0.88, t)) + head * 0.17 * sin(min((t - 0.90) / 0.10, 1.0) * 2.9);
    thick *= sqrt(max(1.0 - pow(clamp((t - 0.90) / 0.10, 0.0, 1.0), 9.0), 0.0));
    float flat_ = mix(0.42, 0.75, head);
    vec2 r = vec2(cos(a), sin(a));
    // Nearly square, with its corners off.
    r /= pow(pow(abs(r.x), 4.0) + pow(abs(r.y), 4.0), 0.25);
    vec2 m = middle(x);
    vec3 p = vec3(x + r.y * thick * flat_, m.y + c.y + across.y * r.x * thick, m.x + side * (9.3 + c.x + across.x * r.x * thick));
    vec3 q = vec3(sin(a) / flat_, across.y * cos(a), side * across.x * cos(a));
    turned = normalize(q);
    world = p;
    own = vec3(VERTEX.x, t, k * 2.0 + side * 0.5 + 0.5);
    lamps = neon(p, turned) * 1.5;
    POSITION = VIEWPROJECTION_MATRIX * vec4(p, 1.0);
}
