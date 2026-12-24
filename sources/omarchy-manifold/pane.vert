VARYING vec3 world;
VARYING vec4 own;
VARYING vec3 place;   // its number, and where in it
VARYING float open;
void MAIN()
{
    own = vec4(VERTEX, UV0.x); place = vec3(UV0.y, UV1);
    vec4 p = turn * own;
    open = 1.0 / (1.0008 - p.w);
    world = p.xyz * open * 100.0;
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
