VARYING vec3 world;
VARYING vec2 spot;
VARYING vec3 turned;

void MAIN()
{
    spot = UV0;
    VERTEX.x += UV0.y * (0.012 + 0.05 * wind) * sin(time * 2.2 + VERTEX.x * 2.0 + VERTEX.z * 1.3);
    world = VERTEX;
    turned = NORMAL;
}
