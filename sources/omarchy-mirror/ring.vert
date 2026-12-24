VARYING vec2 spot;
VARYING float away;
void MAIN()
{
    spot = VERTEX.xy * 0.02;
    vec3 p = vec3(spot * size, 0.0) + (INSTANCE_INDEX == 0 ? first : second);
    away = CAMERA_POSITION.z - p.z;
    POSITION = VIEWPROJECTION_MATRIX * vec4(p, 1.0);
}
