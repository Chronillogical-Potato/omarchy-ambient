VARYING vec3 world;
VARYING vec3 turned;
VARYING vec3 own;
VARYING vec3 lamps;

@common
// It runs on its own track on the left, on its way past the car or falling behind it.
void MAIN()
{
    float x = clamp(rail + VERTEX.x, -300.0, 300.0);
    vec2 m = middle(x);
    float slope = middle(x + 1.0).x - m.x, z = -12.6 + VERTEX.z;
    world = vec3(x - slope * z, m.y + 5.25 + VERTEX.y, m.x + z);
    if (abs(rail) > 330.0) world.y = -500.0;
    own = VERTEX;
    turned = vec3(0.0, 1.0, 0.0);
    lamps = neon(world, vec3(0.0, 0.0, 1.0));
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
