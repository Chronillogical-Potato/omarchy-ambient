VARYING vec4 seen;
void MAIN()
{
    // Behind everything, so that what hides it is not painted twice.
    POSITION = vec4(VERTEX.xy * 0.02, 0.999999, 1.0);
    seen = POSITION;
}
