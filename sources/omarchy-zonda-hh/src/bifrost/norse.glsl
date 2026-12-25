// One light for all that stands beside the bridge: the moon, the marks, and the bridge from
// below; then the haze.
vec3 seen_(vec3 base, vec3 n, vec3 look, float away, vec3 lamps, vec3 edge, float wet, vec3 glow)
{
    if (dot(n, look) < 0.0) n = -n;
    float graze = pow(1.0 - max(dot(n, look), 0.0), 3.0);
    vec3 r = reflect(-look, n), c = lit(base, n, lamps);
    c += heaven(vec3(r.x, abs(r.y), r.z)) * wet * (0.08 + 0.6 * graze);
    c += edge * graze * mix(0.55, 0.20, light) * (0.6 + 0.5 * bass);
    float strong = max(glow.r, max(glow.g, glow.b));
    c = mix(c + glow, mix(c, glow / max(strong, 1e-3) * 0.8, clamp(strong, 0.0, 0.9)), light);
    return mix(c, heaven(vec3(-look.x, max(-look.y, 0.03), -look.z)), smoothstep(110.0, 258.0, away));
}
// Two threads plaited in a band: x along it, y across from -1 to 1. How raised, 0 to 1.
float plait(vec2 p)
{
    float a = sin(p.x) * 0.55, soft = fwidth(p.x) * 0.5 + fwidth(p.y);
    if (soft > 1.2) return 0.4;
    vec2 d = abs(vec2(p.y - a, p.y + a)) * inversesqrt(1.0 + 0.3 * cos(p.x) * cos(p.x));
    float over = step(0.0, cos(p.x) * sin(p.x)), top = over > 0.5 ? d.x : d.y, low_ = over > 0.5 ? d.y : d.x;
    float t = smoothstep(0.26 + soft, 0.20, top), u = smoothstep(0.26 + soft, 0.20, low_) * smoothstep(0.30, 0.42 + soft, top);
    float border = smoothstep(0.84 - soft, 0.90, abs(p.y));
    return max(max(t, u), border);
}
