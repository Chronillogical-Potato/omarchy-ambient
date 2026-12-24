VARYING vec3 spot;
VARYING vec3 tint;
void MAIN()
{
    float r = length(spot.xy), a = (smoothstep(0.35, 0.10, r) + exp(-r * 5.0) * 0.5) * smoothstep(1.0, 0.7, r) * max(spot.z, 0.0);
    FRAGCOLOR = vec4(tint * a, a * light);
}
