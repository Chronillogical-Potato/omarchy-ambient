VARYING vec2 spot;
VARYING float life;
void MAIN()
{
    float m = max(1.0 - abs(spot.y), 0.0) * max(1.0 - abs(spot.x), 0.0);
    FRAGCOLOR = vec4(mix(mix(hueY.rgb, hueR.rgb, 0.45 - 0.3 * life), vec3(1.0, 0.95, 0.85), life * 0.4 * (1.0 - light)) * 1.7, m * life);
}
