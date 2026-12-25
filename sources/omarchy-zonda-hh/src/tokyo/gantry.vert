VARYING vec3 world;
VARYING vec3 turned;
VARYING vec3 own;
VARYING vec3 which;
VARYING vec3 lamps;
VARYING float along;

@common
@place
@haze
// The signs of the expressway, one frame every 384 m.
void MAIN()
{
    float k = floor(here.x / 384.0) + outwards(INSTANCE_INDEX), x = k * 384.0 + 40.0 - here.x;
    vec2 t = heading(x);
    world = put(x, VERTEX, t);
    turned = vec3(NORMAL.x * t.x - NORMAL.z * t.y, NORMAL.y, NORMAL.x * t.y + NORMAL.z * t.x);
    own = vec3(UV0, NORMAL.x);
    which = vec3(UV1.x, mod(k * 2.0 + UV1.y, 4.0), 0.0);
    lamps = neon(world, turned);
    along = x;
    POSITION = !mine(x) ? vec4(2.0, 2.0, 2.0, 1.0) : VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
