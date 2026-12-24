VARYING vec2 planeUv;
VARYING vec3 worldPos;
void MAIN() {
    planeUv = UV0;
    vec4 wp = MODEL_MATRIX * vec4(VERTEX, 1.0);
    worldPos = wp.xyz;
    POSITION = MODELVIEWPROJECTION_MATRIX * vec4(VERTEX, 1.0);
}
