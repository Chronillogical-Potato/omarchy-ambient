VARYING vec3 world;
VARYING vec3 face;
VARYING vec2 stroke;
VARYING vec2 cell;
void MAIN()
{
    stroke = UV0;
    cell = UV1;
    world = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
    face = NORMAL_MATRIX * NORMAL;
    POSITION = MODELVIEWPROJECTION_MATRIX * vec4(VERTEX, 1.0);
}
