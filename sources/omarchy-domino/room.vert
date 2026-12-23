VARYING vec3 way;

void MAIN()
{
    way = VERTEX;
    POSITION = MODELVIEWPROJECTION_MATRIX * vec4(VERTEX, 1.0);
    // Behind everything, so that what hides it is not painted twice.
    POSITION.z = POSITION.w * 0.999999;
}
