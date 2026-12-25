VARYING vec3 world;
VARYING vec3 turned;
VARYING vec3 own;   // across and up (0 to 1), which face: 1 ahead or behind, 0 an edge
VARYING vec4 which; // its number, how many characters tall, how high it is, how wide

@common
@street
@place
// Signs that stand out of the houses over the street, with something to read on both sides.
// Far off, where they are a few pixels in the haze, they draw back into the wall.
void MAIN()
{
    int i = INSTANCE_INDEX;
    float s = (i & 1) == 0 ? 1.0 : -1.0, k = floor(here.x / SIGN) + float(i / 2) - 24.0, x = (k + 0.5) * SIGN - here.x;
    vec4 b = board(k, s);
    vec2 f = front(floor((k + 0.5) * SIGN / LOT), s), t = heading(x);
    float up = min(b.x, f.y - 4.0), high = min(b.y, max(f.y - up, 0.0));
    if (fract(b.w * 31.7) < 0.12) { POSITION = vec4(2.0, 2.0, 2.0, 1.0); return; }
    world = put(x, vec3(VERTEX.x * 0.36, up + VERTEX.y * high, s * (f.x - 0.25 - VERTEX.z * b.z * smoothstep(280.0, 225.0, abs(x)))), t);
    vec3 q = vec3(NORMAL.x, NORMAL.y, -NORMAL.z * s);
    turned = vec3(q.x * t.x - q.z * t.y, q.y, q.x * t.y + q.z * t.x);
    // Seen from behind the car it reads from left to right, and from ahead of it too.
    float across = s > 0.0 ? 1.0 - VERTEX.z : VERTEX.z;
    own = vec3(NORMAL.x > 0.0 ? 1.0 - across : across, VERTEX.y, abs(NORMAL.x));
    which = vec4(b.w, 0.0, high, b.z);
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
