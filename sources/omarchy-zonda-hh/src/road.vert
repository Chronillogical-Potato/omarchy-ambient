VARYING vec3 world;
VARYING vec3 turned;
VARYING vec2 at;
VARYING vec3 lamps;

@common
void MAIN()
{
    // Laid along the lap: x ahead of the car, z from the middle of the road.
    at = vec2(VERTEX.x, VERTEX.z);
    vec2 m = middle(VERTEX.x);
    float slope = (middle(VERTEX.x + 1.0).x - m.x);
    VERTEX = vec3(VERTEX.x - slope * VERTEX.z, VERTEX.y + m.y, VERTEX.z + m.x);
    world = VERTEX;
    POSITION = VIEWPROJECTION_MATRIX * vec4(VERTEX, 1.0);
    turned = normalize(vec3(NORMAL.x - slope * NORMAL.z, NORMAL.yz));
    lamps = neon(world, dot(turned, CAMERA_POSITION - world) < 0.0 ? -turned : turned);
}
