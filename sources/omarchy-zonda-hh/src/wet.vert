VARYING vec3 way;

@track
void MAIN()
{
    // Where the road lies, but as far off as the sky.
    vec2 m = middle(VERTEX.x);
    float slope = (middle(VERTEX.x + 1.0).x - m.x);
    vec3 p = vec3(VERTEX.x - slope * VERTEX.z, VERTEX.y + m.y, VERTEX.z + m.x);
    way = p - CAMERA_POSITION;
    POSITION = VIEWPROJECTION_MATRIX * vec4(p, 1.0);
    POSITION.z = POSITION.w * 0.99999;
}
