VARYING vec3 world;
VARYING vec3 turned;
VARYING vec2 spot;
VARYING vec2 kind;
VARYING vec3 own;

void MAIN()
{
    own = VERTEX;
    world = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
    turned = mat3(MODEL_MATRIX) * NORMAL;
    spot = UV0;
    kind = UV1;
    POSITION = MODELVIEWPROJECTION_MATRIX * vec4(VERTEX, 1.0);
}
