VARYING vec3 world;
VARYING vec3 face;
VARYING vec2 at;
VARYING float front;
void MAIN()
{
    // The front face carries the picture; the rest of the slab is edge.
    front = NORMAL.z;
    at = VERTEX.xy * 0.01 + 0.5;
    world = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
    face = NORMAL_MATRIX * NORMAL;
    POSITION = MODELVIEWPROJECTION_MATRIX * vec4(VERTEX, 1.0);
}
