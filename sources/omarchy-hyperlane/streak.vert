VARYING vec3 glow;

const float TAU = 6.2831853;

// The tunnel's course, in whole waves per lap so the wrap is seamless, seen
// from a camera that always looks down its own stretch of it.
vec2 course(float s)
{
    float a = s / lap * TAU;
    return vec2(sin(a * 5.0) * 210.0 + sin(a * 11.0 + 1.0) * 62.0, cos(a * 4.0) * 150.0 + sin(a * 9.0) * 58.0);
}
vec2 bend(float ahead)
{
    vec2 slope = (course(way + 1.0) - course(way - 1.0)) * 0.5;
    return course(way + ahead) - course(way) - slope * ahead;
}
float hash(float n) { return fract(sin(n * 12.9898 + 4.1) * 43758.5453); }
vec3 ramp(float t)
{
    t = fract(t) * 5.0;
    vec3 c = mix(hueA.rgb, hueC.rgb, clamp(t, 0.0, 1.0));
    c = mix(c, hueE.rgb, clamp(t - 1.0, 0.0, 1.0));
    c = mix(c, hueD.rgb, clamp(t - 2.0, 0.0, 1.0));
    c = mix(c, hueB.rgb, clamp(t - 3.0, 0.0, 1.0));
    return mix(c, hueA.rgb, clamp(t - 4.0, 0.0, 1.0));
}

void MAIN()
{
    float i = float(INSTANCE_INDEX);
    float a = hash(i) * TAU, r = 48.0 + hash(i + 0.3) * 44.0;
    r *= 1.0 + open * (1.0 + hash(i + 0.9) * 5.0);
    // A span that divides the lap, so streaks do not jump at the wrap.
    float span = lap / 8.0;
    float ahead = mod(hash(i + 0.6) * span * 8.0 - way * (1.0 + floor(hash(i + 0.2) * 2.0)), span) - 40.0;
    float fast = clamp((speed - 200.0) / 700.0, 0.0, 1.0);
    vec3 v = VERTEX * 0.01 * vec3(0.7, 0.7, 5.0 + fast * 190.0);
    v += vec3(cos(a) * r, sin(a) * r, -ahead);
    v.xy += bend(ahead);
    vec3 h = ramp(hash(i + 0.8));
    glow = mix(h * (1.2 + fast * 1.6), h * 0.8, light) * smoothstep(1300.0, 700.0, ahead);
    POSITION = VIEWPROJECTION_MATRIX * vec4(v, 1.0);
}
