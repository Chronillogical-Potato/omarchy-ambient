VARYING vec3 at;

float hash(float n) { return fract(sin(n * 12.9898 + 1.7) * 43758.5453); }

void MAIN()
{
    float i = float(INSTANCE_INDEX);
    vec2 p = VERTEX.xy * 0.02;
    float x = mix(-wide, wide, (i + hash(i)) / 9.0) + sin(time * 0.10 + i * 2.0) * 3.0, z = mix(-17.0, 1.0, hash(i + 0.4)), broad = mix(1.4, 3.6, hash(i + 0.8));
    // From the sun, down and spreading.
    float down = 0.5 - 0.5 * p.y;
    vec3 world = vec3(x + (x - 4.0) * down * 0.35 + p.x * broad * (0.5 + down), 14.0 - down * 25.0, z);
    at = vec3(p.x, down, i);
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
