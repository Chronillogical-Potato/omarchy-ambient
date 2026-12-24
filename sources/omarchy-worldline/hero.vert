VARYING vec3 worldPos;
VARYING vec3 worldNrm;
VARYING vec2 uv;
VARYING float shiftMix;

void MAIN() {
    vec4 wp = MODEL_MATRIX * vec4(VERTEX, 1.0);
    worldPos = wp.xyz;
    worldNrm = normalize(NORMAL_MATRIX * NORMAL);
    uv = UV0;
    float inShift = step(0.001, shiftP) * step(shiftP, 0.999);
    shiftMix = inShift > 0.5 ? smoothstep(presentZ + 0.4, presentZ - 0.4, wp.z) : 1.0;
    POSITION = MODELVIEWPROJECTION_MATRIX * vec4(VERTEX, 1.0);
}
