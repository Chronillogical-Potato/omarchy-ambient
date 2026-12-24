VARYING vec2 spot;
void MAIN()
{
    spot = VERTEX.xy * 0.02;
    POSITION = vec4(spot.x, spot.y * NDC_Y_UP, 0.0, 1.0);
}
