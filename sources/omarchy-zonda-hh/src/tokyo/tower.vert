VARYING vec4 at;

@track
@place
// The tower stands beside the road four times in a lap: struts of light, never thinner than
// a pixel.
void MAIN()
{
    float k = floor((here.x - 500.0) / 1536.0 + 0.5), x = k * 1536.0 + 500.0 - here.x, s = mod(k, 2.0) < 0.5 ? 1.0 : -1.0;
    vec2 t = heading(clamp(x, -200.0, 200.0));
    const float HIGH = 150.0;
    vec3 foot = put(clamp(x, -200.0, 200.0), vec3(x - clamp(x, -200.0, 200.0), 0.0, s * 74.0), t) + vec3(0.0, -34.0 - middle(clamp(x, -200.0, 200.0)).y, 0.0);
    vec3 p = foot + VERTEX * HIGH, way = NORMAL;
    float away = distance(p, CAMERA_POSITION), thick = UV1.x * 0.30, wide_ = max(thick, away * 0.0011);
    p += normalize(cross(way, CAMERA_POSITION - p)) * UV0.x * wide_ * 0.5;
    at = vec4(UV0.x, UV1.y, thick / wide_ * smoothstep(400.0, 270.0, abs(x)), UV1.x);
    POSITION = UV1.x < 0.0 || at.z <= 0.0 ? vec4(2.0, 2.0, 2.0, 1.0) : VIEWPROJECTION_MATRIX * vec4(p, 1.0);
}
