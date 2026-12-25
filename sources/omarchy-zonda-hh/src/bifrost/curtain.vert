VARYING vec2 at;
VARYING vec3 place;

@track
// The northern lights that stand on both edges of the bridge: taller in some places,
// gone in others, and never still.
float reach_(float s, float side)
{
    float w = s * 6.2831853 / LAP;
    return clamp(0.52 + 0.34 * sin(w * 23.0 + side * 1.7) + 0.26 * sin(w * 57.0 + side * 4.0 + time * 0.05), 0.0, 1.0);
}
void MAIN()
{
    float x = VERTEX.x, up = VERTEX.y, side = VERTEX.z, s = here.x + x, tall = reach_(s, side);
    vec2 m = middle(x);
    float high = up * mix(2.0, 11.0, tall) * (1.0 + 0.12 * kick);
    // It hangs in folds, wider the higher.
    float w = s * 6.2831853 / LAP, fold = sin(w * 211.0 + time * 0.6 + side) + 0.6 * sin(w * 383.0 - time * 0.9), out_ = 0.35 + 0.10 * high + fold * (0.10 + 0.075 * high) * smoothstep(0.0, 0.3, up);
    vec3 p = vec3(x, 0.93 + m.y + high, m.x + side * (7.30 + max(out_, 0.05)));
    at = vec2(s, up);
    place = vec3(tall, side, distance(p, CAMERA_POSITION));
    POSITION = VIEWPROJECTION_MATRIX * vec4(p, 1.0);
}
