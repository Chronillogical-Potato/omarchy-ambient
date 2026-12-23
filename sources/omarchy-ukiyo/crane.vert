VARYING vec3 own;

void MAIN()
{
    // A loose V crossing the sky, and coming back later from the same side.
    float i = float(INSTANCE_INDEX), side = mod(i, 2.0) * 2.0 - 1.0, rank = ceil(i / 2.0);
    float go = mod(time * 7.0187332 + 90.0, 420.0) - 170.0;
    vec3 at = vec3(go - rank * 9.0, 50.0 + side * rank * 2.2 + sin(time * 0.6 + i) * 1.2 + go * 0.05, -95.0 - rank * side * 7.0);
    own = VERTEX;
    float flap = sin(time * 3.6 + i * 1.3), out_ = abs(VERTEX.z);
    vec3 q = VERTEX;
    q.y += out_ * (flap * 0.55 + 0.12) - out_ * out_ * 0.10 * (1.0 + flap);
    POSITION = VIEWPROJECTION_MATRIX * vec4(at + vec3(q.x, q.y + q.z * 0.35, q.z) * 2.6, 1.0);
}
