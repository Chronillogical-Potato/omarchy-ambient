VARYING vec4 seen;
void MAIN() {
    vec2 q = seen.xy / max(seen.w, 1e-4) * 0.5 + 0.5;
    vec3 col = texture(picture, vec2(q.x, 1.0 - q.y)).rgb;
    FRAGCOLOR = vec4(col * col, 1.0);
}
