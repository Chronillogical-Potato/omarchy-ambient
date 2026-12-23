VARYING vec3 world;
VARYING vec3 turned;

void MAIN()
{
    world = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
    turned = normalize(NORMAL_MATRIX * NORMAL);
    POSITION = MODELVIEWPROJECTION_MATRIX * vec4(VERTEX, 1.0);
}
