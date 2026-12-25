VARYING vec3 at;    // from the deck (0) to the blade (1), across it, which one
VARYING vec2 lit_;  // how bright, and how far ahead

@track
@blade
// The stays, that fan out from each blade to the edge of the deck on both sides of it. A
// line of light that is never thinner than a pixel: it gets dimmer instead.
void MAIN()
{
    int i = INSTANCE_INDEX;
    float side = (i & 1) == 0 ? 1.0 : -1.0, x = pylon(i), t = VERTEX.x, k = VERTEX.z, n = abs(k) - 1.0, out_ = sign(k) * (6.0 + 4.0 * n);
    vec2 m = middle(x), q = middle(x + out_), c = blade(0.50 + 0.056 * n);
    float up = 52.0 * (1.0 - risen(x));
    vec3 a = vec3(x + out_, q.y + 0.93, q.x + side * 7.30), b = vec3(x, m.y + c.y - up, m.x + side * (7.0 + c.x)), p = mix(a, b, t);
    float away = distance(p, CAMERA_POSITION), wide_ = max(0.022, away * 0.0009);
    p += normalize(cross(b - a, CAMERA_POSITION - p)) * VERTEX.y * wide_ * 1.8;
    at = vec3(t, VERTEX.y, k + float(i) * 3.0);
    lit_ = vec2(sqrt(0.022 / wide_) * smoothstep(205.0, 150.0, x) * smoothstep(1.5, 6.0, away), p.x);
    POSITION = VIEWPROJECTION_MATRIX * vec4(p, 1.0);
}
