VARYING vec3 dir;
VARYING vec4 seen;
void MAIN()
{
    dir = VERTEX;
    POSITION = MODELVIEWPROJECTION_MATRIX * vec4(VERTEX, 1.0);
    // Behind everything, so that what hides it is not painted twice.
    POSITION.z = POSITION.w * 0.999999;
    seen = POSITION;
    seen.y *= NDC_Y_UP;
}
