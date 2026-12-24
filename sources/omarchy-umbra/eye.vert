VARYING vec2 spot;
VARYING vec4 seen;
void MAIN()
{
    spot = VERTEX.xy * 0.02;
    vec3 f = normalize(CAMERA_POSITION - eyeAt), right = normalize(cross(vec3(0.0, 1.0, 0.0), f)), up = cross(f, right);
    seen = VIEWPROJECTION_MATRIX * vec4(eyeAt + (right * spot.x + up * spot.y) * 118.0, 1.0);
    POSITION = seen;
    seen.y *= NDC_Y_UP;
}
