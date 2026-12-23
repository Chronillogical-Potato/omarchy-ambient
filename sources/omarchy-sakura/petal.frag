VARYING vec2 spot;
VARYING vec4 tone;

vec3 pond() { return mix(mix(sky.rgb * 0.5, hueB.rgb, 0.05), mix(sky.rgb, hueC.rgb, 0.25), light); }
// What is seen in the water is darker and bluer than what stands over it.
vec3 dip(vec3 c, float y) { return flip < 0.5 ? c : mix(c, pond(), 0.45 + 0.35 * smoothstep(0.0, 55.0, abs(y))); }

void MAIN()
{
    float w = 0.66 * sqrt(max(0.0, 1.0 - spot.y * spot.y)) * (0.78 + 0.3 * spot.y);
    if (abs(spot.x) > w || spot.y > 0.80 + abs(spot.x) * 0.75) discard;
    vec3 white = mix(ink.rgb, vec3(1.0), mix(0.3, 0.8, light));
    vec3 col = mix(hueB.rgb, white, 0.22 + 0.42 * tone.x);
    col = mix(col, mix(hueB.rgb, hueF.rgb, 0.5), smoothstep(0.1, -0.9, spot.y) * 0.6);
    col *= tone.z > 0.0 ? 1.0 : 0.78;
    // Against the moon they have to be darker than it.
    vec3 drawn = mix(hueB.rgb, hueF.rgb, 0.30 + 0.3 * tone.w) * (0.62 + 0.3 * tone.x);
    drawn = mix(drawn, vec3(1.0), light * 0.92);
    col = mix(col, drawn, tone.y);
    col *= mix(1.25, 1.0, light);
    FRAGCOLOR = vec4(dip(col, 20.0), 1.0);
}
