VARYING vec2 spot;
VARYING float far;

void MAIN()
{
    vec3 p = VERTEX * 0.02;
    far = p.y * 0.5 + 0.5;
    float flick = 0.8 + 0.2 * sin(time * 18.0 + far * 9.0);
    spot = UV0;
    VERTEX = vec3(-(far * far) * 0.55 * rev * flick, p.x * 0.05 * (1.0 - far * 0.7), p.z * 0.05 * (1.0 - far * 0.7));
    POSITION = MODELVIEWPROJECTION_MATRIX * vec4(VERTEX, 1.0);
}
