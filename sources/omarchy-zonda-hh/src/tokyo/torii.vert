VARYING vec3 world;
VARYING vec3 turned;
VARYING vec3 own;
VARYING vec3 which;
VARYING vec3 lamps;
VARYING float along;

@common
@place
@haze
// A gate every 192 m.
void MAIN()
{
    float k = floor(here.x / 192.0) + outwards(INSTANCE_INDEX), x = (k + 0.5) * 192.0 - here.x;
    vec2 t = heading(x);
    world = put(x, VERTEX, t);
    turned = vec3(NORMAL.x * t.x - NORMAL.z * t.y, NORMAL.y, NORMAL.x * t.y + NORMAL.z * t.x);
    own = VERTEX;
    which = vec3(UV1.x, UV0);
    lamps = neon(world, turned);
    along = x;
    POSITION = !mine(x) ? vec4(2.0, 2.0, 2.0, 1.0) : VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
