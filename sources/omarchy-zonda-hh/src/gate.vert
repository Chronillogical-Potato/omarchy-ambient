VARYING vec3 world;
VARYING vec3 turned;
VARYING vec3 own;
VARYING vec3 at;
VARYING vec3 gas_;
VARYING vec2 burn;
VARYING vec3 lamps;

@common
void MAIN()
{
    // One mark for each copy, as wide as the road and more: the car goes through its
    // middle. Seen from ahead of it, it is turned over so that it reads the right way.
    float k = floor(here.x / GATE) + float(INSTANCE_INDEX) - 16.0, x = k * GATE - here.x, s = SIZE * (1.0 + 0.03 * kick);
    if (stands(k) < 0.5) { POSITION = vec4(2.0, 2.0, 2.0, 1.0); return; }
    float side = CAMERA_POSITION.x > x ? -1.0 : 1.0;
    vec2 r = wheel(k, x), m = middle(x), p = vec2(VERTEX.x * side, VERTEX.y), n = vec2(NORMAL.x * side, NORMAL.y);
    p = vec2(p.x * r.x - p.y * r.y, p.x * r.y + p.y * r.x) * s;
    n = vec2(n.x * r.x - n.y * r.y, n.x * r.y + n.y * r.x);
    own = vec3(VERTEX.xy, k);
    at = vec3(x, p.y + HUB, p.x);
    VERTEX = vec3(x - VERTEX.z * side * SIZE, at.y + m.y, p.x + m.x);
    turned = vec3(-NORMAL.z * side, n.y, n.x);
    world = VERTEX;
    gas_ = tint(k);
    burn = vec2(burning(k, x), 0.0);
    burn.y = min(burn.x, 0.9 + 0.22 * burn.x);
    lamps = neon(world, turned);
    POSITION = VIEWPROJECTION_MATRIX * vec4(VERTEX, 1.0);
}
