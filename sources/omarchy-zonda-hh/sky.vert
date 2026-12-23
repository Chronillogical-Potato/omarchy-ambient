VARYING vec3 way;

void MAIN()
{
    way = VERTEX;
    POSITION = VIEWPROJECTION_MATRIX * vec4(CAMERA_POSITION + VERTEX, 1.0);
    // Behind everything, so that what hides it is not painted twice.
    POSITION.z = POSITION.w * 0.999999;
}
