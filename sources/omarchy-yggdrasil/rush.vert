VARYING vec2 spot;
void MAIN()
{
    spot = VERTEX.xy * 0.02;
    POSITION = vec4(spot, 0.0, 1.0);
}
