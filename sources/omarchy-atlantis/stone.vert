VARYING vec3 world;
VARYING vec3 turned;
VARYING vec3 own;
VARYING vec2 along;

void MAIN()
{
    own = VERTEX;
    along = UV0;
    world = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
    turned = normalize(NORMAL_MATRIX * NORMAL);
    POSITION = MODELVIEWPROJECTION_MATRIX * vec4(VERTEX, 1.0);
}
