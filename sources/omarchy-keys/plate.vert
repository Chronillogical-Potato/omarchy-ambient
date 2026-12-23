VARYING vec3 world;
VARYING vec3 face;
void MAIN()
{
    world = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
    face = NORMAL;
    POSITION = MODELVIEWPROJECTION_MATRIX * vec4(VERTEX, 1.0);
}
