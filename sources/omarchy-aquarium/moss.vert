VARYING vec3 world;
VARYING vec4 leaf;

void MAIN()
{
    // Tufts on the ends of the branches, breathing with the water.
    vec3 p = VERTEX;
    float a = sin(time * 0.9 + p.x * 0.8 + p.y * 0.6) * 0.10 + sin(time * 1.9 + UV1.x * 40.0) * 0.03;
    p += vec3(a, a * 0.3, a * 0.5) * (0.4 + UV0.y) * (1.0 + 0.8 * bass);
    world = (MODEL_MATRIX * vec4(p, 1.0)).xyz;
    leaf = vec4(UV0, UV1);
    POSITION = MODELVIEWPROJECTION_MATRIX * vec4(p, 1.0);
}
