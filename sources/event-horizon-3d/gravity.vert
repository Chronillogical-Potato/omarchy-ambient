VARYING vec3 dir;
void MAIN()
{
    dir = VERTEX;
    POSITION = MODELVIEWPROJECTION_MATRIX * vec4(VERTEX, 1.0);
    // Draw after all opaque rocks so occluded 170-step rays are rejected by Early-Z.
    POSITION.z = POSITION.w * 0.999999;
}
