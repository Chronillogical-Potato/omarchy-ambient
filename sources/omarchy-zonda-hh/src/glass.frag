VARYING vec3 world;
VARYING vec3 turned;
VARYING vec2 spot;
VARYING vec2 kind;
VARYING vec3 own;

@common
void MAIN()
{
    vec3 n = normalize(turned), look = normalize(CAMERA_POSITION - world);
    if (dot(n, look) < 0.0) n = -n;
    vec3 r = reflect(-look, n);
    float face = max(dot(n, look), 0.0), mirror = 0.05 + 0.70 * pow(1.0 - face, 5.0);
    vec3 over = vec3(r.x, max(r.y, 0.0), r.z), c = clouded(over, clouds(over));
    float hot = pow(max(dot(r, sun), 0.0), 700.0) * 3.0;
    c = mix(c, vec3(dot(c, vec3(0.30, 0.59, 0.11))), 0.45);
    mirror *= mix(0.9, 0.75, light);
    vec3 col = c * mirror * mix(1.5, 0.75, light) + sunshine() * hot + mix(vec3(0.010, 0.014, 0.024), vec3(0.030, 0.034, 0.050), light);
    // The black seal around it, round in the corners.
    vec2 away = vec2((0.5 - abs(spot.y - 0.5)) * mix(1.30, 0.91, spot.x), spot.x * 1.05);
    vec2 turn = max(vec2(0.110) - away, vec2(0.0));
    float seal = smoothstep(-0.003, 0.003, max(length(turn) - 0.092, max(0.018 - away.x, 0.018 - away.y)));
    col = mix(col, vec3(0.010), seal);
    // A darker band along the top.
    float band = smoothstep(0.86, 0.90, spot.x + 0.05 * pow(abs(spot.y - 0.5) * 2.0, 3.0));
    // Weighed here, so that what is behind the whole scene never shows through.
    float veil = clamp(mirror * 0.8 + mix(0.24, 0.30, light) + 0.35 * band + hot + seal, 0.0, 1.0);
    FRAGCOLOR = vec4(col * veil, veil);
}
