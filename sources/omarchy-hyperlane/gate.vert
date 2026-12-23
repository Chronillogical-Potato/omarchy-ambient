VARYING vec3 world;
VARYING vec3 face;
VARYING vec3 hue;
VARYING vec2 stroke;
VARYING float ahead;
VARYING float near;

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
    const float APART = 24.0 * 14.0;
    float k = floor(way / APART) + float(INSTANCE_INDEX);
    ahead = k * APART - way + 20.0;
    float id = mod(k, lap / APART);
    float a = floor(hash(id) * 4.0) * TAU / 4.0;
    // Gates swing like a lock being picked, and stand square as they pass.
    a += sin(time * 0.9 + id * 1.7) * 1.2 * smoothstep(60.0, 900.0, ahead);
    float s = sin(a), c = cos(a);
    float size = 13.2 * (1.0 + open * 0.35);
    vec3 v = VERTEX * size;
    v.xy = mat2(c, s, -s, c) * v.xy;
    vec3 n = NORMAL;
    n.xy = mat2(c, s, -s, c) * n.xy;
    hue = ramp(id * 0.17 + UV0.x * 0.25);
    stroke = UV0;
    near = exp(-abs(ahead) * 0.006);
    v.z -= ahead;
    v.xy += bend(ahead);
    world = v;
    face = n;
    POSITION = VIEWPROJECTION_MATRIX * vec4(v, 1.0);
}
