VARYING vec3 way;

void MAIN()
{
    way = VERTEX;
    POSITION = VIEWPROJECTION_MATRIX * vec4(CAMERA_POSITION + VERTEX, 1.0);
    // Behind everything opaque, so occluded sky pixels are rejected by Early-Z.
    POSITION.z = POSITION.w * 0.999999;
}
