VARYING vec3 tone;
VARYING vec2 spot;

void MAIN()
{
    float s = smoothstep(0.5, 0.1, abs(spot.x)) * (1.0 - 2.0 * abs(spot.y)) * mix(1.0, 0.6, light);
    FRAGCOLOR = vec4(tone * s, 0.0);
}
