VARYING vec3 own;
VARYING vec3 face;
VARYING vec3 world;
VARYING float loud;

vec3 pond() { return mix(mix(sky.rgb * 0.5, hueB.rgb, 0.05), mix(sky.rgb, hueC.rgb, 0.25), light); }
// What is seen in the water is darker and bluer than what stands over it.
vec3 dip(vec3 c, float y) { return flip < 0.5 ? c : mix(c, pond(), 0.45 + 0.35 * smoothstep(0.0, 55.0, abs(y))); }

void MAIN()
{
    vec3 dark = mix(sky.rgb * 0.3, ink.rgb, light);
    vec3 col = dark;
    if (cord < 0.5 && abs(own.y) < 0.86 && abs(face.y) < 0.5) {
        float a = atan(own.x, own.z);
        vec3 toEye = normalize(CAMERA_POSITION - world);
        float round_ = max(dot(normalize(face), toEye), 0.0);
        col = mix(mix(hueD.rgb, hueF.rgb, 0.30), mix(hueD.rgb, vec3(1.0), 0.4), round_ * 0.7);
        col *= mix(1.45, 0.95, light) * (0.45 + 0.55 * round_) * (0.92 + 0.08 * sin(time * 5.0 + hook.x * 3.0));
        col *= 1.0 + loud * mix(1.1, 0.10, light);
        col *= 0.86 + 0.14 * smoothstep(0.0, 0.2, abs(fract(own.y * 5.0) - 0.5));
        vec2 q = vec2(a * 0.95, own.y * 1.05);
        float m = texture(mask, clamp(q * 0.36 + 0.5, 0.0, 1.0)).r * step(abs(a), 1.3);
        col = mix(col, mix(dark, hueF.rgb * 0.5, 0.5), m * 0.92);
    }
    FRAGCOLOR = vec4(dip(col, world.y), 1.0);
}
