VARYING vec3 world;
void MAIN()
{
    vec3 f = normalize(CAMERA_POSITION), right = normalize(cross(vec3(0.0, 1.0, 0.0), f)), up = cross(f, right);
    float d = length(CAMERA_POSITION), wide = ball * 1.5 * d / sqrt(max(d * d - ball * ball, d * d * 0.02));
    world = (right * VERTEX.x + up * VERTEX.y) * 0.02 * wide;
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0); POSITION.z = POSITION.w * 0.0001;
}
