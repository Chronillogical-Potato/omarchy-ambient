VARYING vec2 spot;
VARYING vec3 world;
VARYING vec4 trait;
VARYING float loud;

vec3 pond() { return mix(mix(sky.rgb * 0.5, hueB.rgb, 0.05), mix(sky.rgb, hueC.rgb, 0.25), light); }
// What is seen in the water is darker and bluer than what stands over it.
vec3 dip(vec3 c, float y) { return flip < 0.5 ? c : mix(c, pond(), 0.45 + 0.35 * smoothstep(0.0, 55.0, abs(y))); }

void MAIN()
{
    // Five petals, notched at the tip.
    float r = length(spot), a = atan(spot.y, spot.x), five = a * 5.0 / 6.2832;
    float f = abs(fract(five) - 0.5) * 2.0;
    float edge = 0.97 * pow(max(1.0 - f * f, 0.0), 0.33) - 0.17 * smoothstep(0.30, 0.0, f);
    if (r > max(edge, 0.16)) discard;
    float id = trait.x;
    vec3 white = mix(ink.rgb, vec3(1.0), mix(0.35, 0.9, light));
    vec3 pink = mix(hueB.rgb, white, 0.32 + 0.38 * fract(id * 5.3));
    vec3 col = mix(mix(hueB.rgb, hueF.rgb, 0.45), pink, smoothstep(0.05, 0.55, r));
    // The creases between petals.
    col *= 0.80 + 0.20 * smoothstep(1.0, 0.7, f);
    float lit = 0.62 + 0.42 * max(trait.w, 0.0) + 0.34 * trait.z;
    // Light comes through them from behind.
    lit += 0.6 * max(trait.y, 0.0);
    col *= mix(lit, 0.62 + 0.42 * lit, light);
    if (r < 0.27 && fract(a * 1.9 + r * 9.0) < 0.42) col = mix(col, hueD.rgb, 0.8);
    col += hueD.rgb * 0.16 * exp(-max(world.y - 8.0, 0.0) * 0.10) * (1.0 - light);
    col *= 1.0 + loud * loud * mix(1.2, 0.14, light);
    FRAGCOLOR = vec4(dip(col, world.y), 1.0);
}
