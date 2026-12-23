VARYING vec3 hue;
VARYING vec3 face;
void MAIN()
{
    float lit = 0.35 + 0.75 * max(dot(normalize(face), normalize(vec3(0.4, 0.8, 0.5))), 0.0);
    FRAGCOLOR = vec4(mix(hue * lit, min(hue, vec3(0.9)) * (0.5 + 0.5 * lit), light), 1.0);
}
