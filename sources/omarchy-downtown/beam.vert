VARYING float up;
VARYING vec3 world;
VARYING vec3 out_;
void MAIN()
{
    up = 0.5 - VERTEX.y * 0.01;
    world = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
    out_ = NORMAL_MATRIX * NORMAL;
    POSITION = MODELVIEWPROJECTION_MATRIX * vec4(VERTEX, 1.0);
}
