VARYING vec3 own;
VARYING vec3 world;

@common
// The line at the end of a lap: squares of light on the road and on a screen over it.
void MAIN()
{
    bool ground = own.x > 5.0;
    vec2 p = ground ? vec2(own.x - 10.0, own.z) : vec2(own.y - 6.2, own.z);
    float a = max(fwidth(p.x), fwidth(p.y)), check = mod(floor(p.x / 0.7) + floor(p.y / 0.7 + (ground ? 0.0 : floor(time * 5.0))), 2.0), away = distance(CAMERA_POSITION, world);
    check = mix(check, 0.5, smoothstep(0.3, 0.8, a));
    vec3 c = mix(sky.rgb * 0.05, mix(gas(hueD.rgb), vec3(1.0), 0.5), check) * (ground ? 0.6 : 0.95 + 0.4 * kick);
    float in_ = smoothstep(285.0, 200.0, away) * (ground ? 0.9 : 0.96);
    FRAGCOLOR = vec4(c * in_, in_);
}
