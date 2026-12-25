VARYING vec3 world;
VARYING vec3 turned;
VARYING vec4 own;   // the face (across and up), 0 a face or 1 an edge, which one
VARYING vec3 lamps;

@common
// Slabs of black glass that hang in the air beside the road, one every 48 m, by turns.
void MAIN()
{
    int i = INSTANCE_INDEX;
    float k = floor(here.x / 48.0) + float(i) - 5.0, id = mod(k, LAP / 48.0), side = mod(k, 2.0) < 0.5 ? 1.0 : -1.0, h = hash(id + 0.25), g = hash(id + 0.75);
    float x = k * 48.0 + 4.0 * h - here.x, turn_ = side * (0.30 + 0.25 * h);
    vec3 v = VERTEX * (9.0 + 3.5 * g), n = NORMAL;
    mat2 r = mat2(cos(turn_), sin(turn_), -sin(turn_), cos(turn_));
    v.xz = r * v.xz; n.xz = r * n.xz;
    vec2 m = middle(x);
    world = vec3(x + v.x, m.y - 0.6 + 0.35 * sin(time * 0.5 + id) + 0.25 * kick + v.y, m.x + side * (15.0 + 4.5 * h) + v.z);
    turned = n;
    own = vec4(UV0, UV1.x, id);
    if (UV1.y < 0.0) own.x = -own.x;
    lamps = neon(world, n) * 1.4;
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
