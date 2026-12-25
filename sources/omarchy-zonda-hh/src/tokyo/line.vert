VARYING vec3 own;
VARYING vec3 world;

@track
@place
void MAIN()
{
    vec2 t = heading(goal);
    world = put(goal, VERTEX, t);
    if (goal > 300.0 || goal < -60.0) world.y = -500.0;
    // The piece on the ground is told by its x.
    own = vec3(UV1.x > 0.5 ? VERTEX.x + 10.0 : 0.0, VERTEX.yz);
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
