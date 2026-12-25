VARYING vec3 world;
VARYING vec3 turned;
VARYING vec3 own;
VARYING vec3 which;
VARYING vec3 lamps;

@common
@place
// A gate every 192 m, halfway between two marks.
void MAIN()
{
    float k = floor(here.x / 192.0) + float(INSTANCE_INDEX) - 1.0, x = (k + 0.5) * 192.0 - here.x;
    vec2 t = heading(x);
    world = put(x, VERTEX, t);
    world.y -= 60.0 * (1.0 - risen(x));
    turned = vec3(NORMAL.x * t.x - NORMAL.z * t.y, NORMAL.y, NORMAL.x * t.y + NORMAL.z * t.x);
    own = VERTEX;
    which = vec3(UV1.x, UV0);
    lamps = neon(world, turned);
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
