VARYING vec3 dir;
VARYING vec4 seen;
// The sky comes from a small picture, being soft. The ball that grows bends what is behind its rim.
void MAIN()
{
    vec2 q = seen.xy / seen.w * 0.5 + 0.5;
    vec3 col = texture(picture, vec2(q.x, 1.0 - q.y)).rgb;
    FRAGCOLOR = vec4(col * col, 1.0);
}
