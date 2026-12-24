VARYING vec3 worldPos;
VARYING vec2 floorUv;
VARYING float shiftMix;
VARYING float presentHit;
VARYING vec4 seen;

void MAIN() {
    vec3 p = vec3(VERTEX.x * 26.0, -0.5, VERTEX.z * 28.0);
    worldPos = p;
    floorUv = UV0;
    float inShift = step(0.001, shiftP) * step(shiftP, 0.999);
    shiftMix = inShift > 0.5 ? smoothstep(presentZ + 0.3, presentZ - 0.3, p.z) : 1.0;
    presentHit = exp(-pow((p.z - presentZ) / 0.55, 2.0));
    POSITION = VIEWPROJECTION_MATRIX * vec4(p, 1.0);
    seen = POSITION;
}
