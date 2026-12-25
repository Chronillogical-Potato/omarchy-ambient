VARYING vec3 world;
VARYING vec3 turned;
VARYING vec4 own;   // the face (0 to 1 across and up), 0 stone or 1 rock, which one
VARYING vec3 lamps;

@common
// Rune stones on stacks of rock that stand out of the fjord, one every 48 m, by turns.
void MAIN()
{
    int i = INSTANCE_INDEX;
    float k = floor(here.x / 48.0) + float(i) - 5.0, id = mod(k, LAP / 48.0), side = mod(k, 2.0) < 0.5 ? 1.0 : -1.0, h = hash(id + 0.25), g = hash(id + 0.75);
    float x = k * 48.0 + 4.0 * h - here.x, rock = UV1.x, high = 6.2 + 2.4 * g, turn_ = side * (0.30 + 0.30 * h);
    vec3 v = VERTEX * high, n = NORMAL;
    v.y -= 0.6 * smoothstep(0.02, 0.0, VERTEX.y) * rock;
    // It has stood there for long, and leans.
    float lean_ = (g - 0.5) * 0.16;
    if (rock < 0.5) v.z += v.y * lean_;
    mat2 r = mat2(cos(turn_), sin(turn_), -sin(turn_), cos(turn_));
    v.xz = r * v.xz; n.xz = r * n.xz;
    vec2 m = middle(x + v.x);
    world = vec3(x + v.x, m.y - 0.4 + v.y, m.x + side * (13.4 + 4.0 * h) + v.z);
    turned = n;
    own = vec4(UV0, rock, id);
    if (UV1.y < 0.0) own.x = 1.0 - own.x;
    lamps = neon(world, n) * 1.4;
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
