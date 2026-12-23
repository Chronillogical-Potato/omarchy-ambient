VARYING vec3 dir;

void MAIN()
{
    dir = VERTEX;
    POSITION = MODELVIEWPROJECTION_MATRIX * vec4(VERTEX, 1.0);
    // Behind all opaque ruins, sand, kelp and fish so Early-Z rejects occluded water rays.
    POSITION.z = POSITION.w * 0.999999;
}
