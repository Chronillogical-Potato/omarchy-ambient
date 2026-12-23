VARYING vec3 at;

float hash(float n) { return fract(sin(n * 12.9898 + 1.7) * 43758.5453); }

void MAIN()
{
    float side = 1.0 - at.x * at.x;
    float beam = 0.55 + 0.45 * sin(at.x * 5.0 + time * 0.5 + at.z * 3.0) * sin(at.x * 9.0 - time * 0.37 + at.z);
    float a = side * side * beam * smoothstep(1.0, 0.25, at.y) * smoothstep(0.0, 0.08, at.y) * (0.6 + 0.4 * sin(time * 0.3 + at.z * 1.9));
    a *= mix(0.11, 0.08, light) * (1.0 + kick * 0.9 + bass * 0.5);
    vec3 col = mix(mix(hueC.rgb, vec3(1.0), 0.5), vec3(1.0), light);
    FRAGCOLOR = vec4(col * a, a * light * 0.6);
}
