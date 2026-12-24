VARYING vec3 world;
VARYING vec3 turned;
VARYING vec2 trait;
void MAIN()
{
    trait = vec2(UV0.y, UV1.y);
    turned = NORMAL;
    world = VERTEX - NORMAL * UV1.y * 0.9 * smoothstep(grown - 6.0, grown - 1.0, abs(UV0.y));
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
