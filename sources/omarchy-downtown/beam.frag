VARYING float up;
VARYING vec3 world;
VARYING vec3 out_;
void MAIN()
{
    float soft = pow(abs(dot(normalize(out_), normalize(CAMERA_POSITION - world))), 1.6);
    vec3 hue = which < 0.5 ? hueA.rgb : (which < 1.5 ? hueC.rgb : (which < 2.5 ? hueB.rgb : hueA.rgb));
    float a = soft * pow(1.0 - clamp(up, 0.0, 1.0), 1.7) * mix(0.42, 0.10, light) * (1.0 + kick * 1.3);
    FRAGCOLOR = vec4(hue, a);
}
