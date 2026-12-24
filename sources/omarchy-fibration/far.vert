VARYING vec4 seen;
void MAIN()
{
    POSITION = vec4(VERTEX.xy * 0.02, 0.999999, 1.0);
    seen = POSITION;
}
