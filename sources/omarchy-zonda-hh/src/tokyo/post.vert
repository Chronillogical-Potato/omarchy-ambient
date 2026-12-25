VARYING vec3 world;
VARYING vec3 turned;
VARYING vec2 at;
VARYING vec3 lamps;

@common
@place
void MAIN()
{
    float x = (floor(here.x / 24.0) + float(INSTANCE_INDEX) - 16.0) * 24.0 - here.x;
    vec2 t = heading(x);
    world = put(x, vec3(VERTEX.x * 1.1, mix(-34.0, 4.5, VERTEX.y), -12.0 - VERTEX.z * 1.2), t);
    turned = vec3(NORMAL.x * t.x - NORMAL.z * t.y, NORMAL.y, NORMAL.x * t.y + NORMAL.z * t.x);
    at = vec2(x, 0.0);
    lamps = neon(world, turned);
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
