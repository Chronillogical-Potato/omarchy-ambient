VARYING vec2 spot;
VARYING float life;
float hash(float n) { return fract(sin(n * 12.9898 + 1.7) * 43758.5453); }
// Thrown off the rim as from a wheel.
void MAIN()
{
    float i = float(INSTANCE_INDEX), a = hash(i), b = hash(i + 0.31), c = hash(i + 0.67), e = hash(i + 0.93);
    vec3 center = INSTANCE_INDEX % 2 == 0 ? first : second;
    float t = fract(b + time * floor(500.0 + 900.0 * c) / 6283.1853 * 1.0), rim = size * 0.72;
    float u = a * 6.2832 + time * 0.2;
    vec2 out_ = vec2(cos(u), sin(u)), go = vec2(-out_.y, out_.x) * (0.8 + 0.6 * e) + out_ * (0.15 + 0.5 * c);
    float fast = rim * (0.5 + 0.7 * e) * (1.0 + 0.6 * kick);
    vec2 v = go * fast * exp(-t * 1.4) + vec2(0.0, -rim * 0.5 * t);
    vec2 p = out_ * rim + go * fast * (1.0 - exp(-t * 1.4)) / 1.4 + vec2(0.0, -rim * 0.25 * t * t);
    vec3 at = center + vec3(p, (c - 0.5) * rim * 0.5 * t);
    vec2 along = normalize(v), side = vec2(-along.y, along.x);
    spot = VERTEX.xy * 0.02;
    float away = CAMERA_POSITION.z - at.z;
    life = (1.0 - t) * smoothstep(900.0, 500.0, away) * smoothstep(2.0, 12.0, away);
    at.xy += along * spot.x * length(v) * 0.055 + side * spot.y * max(0.10, away * 0.0011);
    POSITION = VIEWPROJECTION_MATRIX * vec4(at, 1.0);
}
