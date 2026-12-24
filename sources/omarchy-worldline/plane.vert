VARYING vec2 spot;
void MAIN()
{
    // All of the picture, whatever its shape: 1 is half its height.
    spot = VERTEX.xy * 0.02 * vec2(aspect, 1.0);
    POSITION = vec4(VERTEX.x * 0.02, VERTEX.y * 0.02 * NDC_Y_UP, 0.999999, 1.0);
}
