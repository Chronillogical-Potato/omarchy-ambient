VARYING vec4 seen;
void MAIN()
{
    // Behind everything, so that what hides it is not painted twice.
    POSITION = vec4(VERTEX.x * 0.02, VERTEX.y * 0.02 * NDC_Y_UP, 0.999999, 1.0);
    seen = vec4(VERTEX.xy * 0.02, 0.0, 1.0);
}
