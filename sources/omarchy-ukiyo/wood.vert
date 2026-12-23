VARYING vec3 own;
VARYING vec3 turned;
VARYING vec3 world;
void MAIN()
{
    own = VERTEX * 0.02;
    // The outline is the same shape a little larger, seen from inside.
    vec3 size = vec3(length(MODEL_MATRIX[0].xyz), length(MODEL_MATRIX[1].xyz), length(MODEL_MATRIX[2].xyz));
    world = (MODEL_MATRIX * vec4(VERTEX + own * outline / size, 1.0)).xyz;
    // The top beams sweep up toward their ends.
    float x = world.x - middle.x;
    world.y += bend * x * x;
    turned = normalize(NORMAL_MATRIX * NORMAL);
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
