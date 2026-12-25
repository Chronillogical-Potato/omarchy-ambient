VARYING vec3 world;
VARYING vec3 turned;
VARYING vec3 own;   // around, along, which one
VARYING vec3 lamps;

@common
@blade
void MAIN()
{
    int i = INSTANCE_INDEX;
    float side = (i & 1) == 0 ? 1.0 : -1.0, x = pylon(i), t = VERTEX.y, a = VERTEX.x * 6.2831853, e = 0.004;
    vec2 c = blade(t), d = normalize(blade(t + e) - blade(t - e)), across = vec2(d.y, -d.x);
    // Deep across the road and thin along it, with an edge on the side of the road.
    float deep = mix(1.55, 0.10, pow(t, 0.8)), thin = mix(0.62, 0.06, t);
    vec2 r = vec2(cos(a), sin(a) * (0.62 + 0.38 * cos(a)));
    vec2 m = middle(x), s = normalize(vec2(cos(a) / deep, sin(a) / thin));
    vec3 p = vec3(x + r.y * thin, m.y + c.y + across.y * r.x * deep - 52.0 * (1.0 - risen(x)), m.x + side * (7.3 + c.x + across.x * r.x * deep));
    turned = normalize(vec3(s.y, across.y * s.x, side * across.x * s.x));
    world = p;
    own = vec3(VERTEX.x, t, float(i / 2) + floor(here.x / 96.0));
    lamps = neon(p, turned) * 1.5;
    POSITION = VIEWPROJECTION_MATRIX * vec4(p, 1.0);
}
