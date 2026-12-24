VARYING vec3 worldPos;
VARYING vec3 worldNrm;
VARYING vec2 uv;
VARYING float shiftMix;
VARYING float shiftCrest;

const float PI = 3.14159265359;

void MAIN()
{
    vec4 wp = MODEL_MATRIX * vec4(VERTEX, 1.0);
    worldPos = wp.xyz;
    worldNrm = normalize(NORMAL_MATRIX * NORMAL);
    uv = UV0;

    float field = dot(normalize(wp.xyz + vec3(0.0, 0.001, 0.0)), normalize(vec3(0.55, 0.72, 0.42))) * 0.45
                + wp.y * 0.12;
    float front = mix(-1.35, 1.35, smoothstep(0.0, 1.0, shiftP));
    shiftMix = smoothstep(front + 0.16, front - 0.16, field);
    float inShift = step(0.001, shiftP) * step(shiftP, 0.999);
    shiftCrest = exp(-pow((field - front) / 0.12, 2.0)) * sin(clamp(shiftP, 0.0, 1.0) * PI) * inShift;

    POSITION = MODELVIEWPROJECTION_MATRIX * vec4(VERTEX, 1.0);
}
