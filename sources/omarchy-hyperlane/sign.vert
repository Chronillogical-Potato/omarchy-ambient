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
    // The name hangs across the lane once every eighth of a lap, halfway
    // between two gates, and breaks up around the camera.
    float apart = lap / 8.0;
    ahead = mod(apart * 0.625 - way, apart) - 60.0;
    float id = floor(mod(way + ahead + 1.0, lap) / apart);
    float cell = UV1.x * 7.31 + UV1.y * 91.7;
    float a = hash(cell), b = hash(cell + 0.5);
    float go = smoothstep(215.0, -40.0, ahead - length(UV1) * 0.7);
    go *= go;
    float s = sin(go * (a * 14.0 - 7.0)), c = cos(go * (a * 14.0 - 7.0));
    vec3 middle = vec3(UV1, 0.0);
    vec3 v = VERTEX - middle, n = NORMAL;
    v = vec3(v.x * c - v.z * s, v.y, v.x * s + v.z * c);
    n = vec3(n.x * c - n.z * s, n.y, n.x * s + n.z * c);
    vec2 away = normalize(UV1 + vec2(a - 0.5, b - 0.5) * 8.0);
    v = (v + middle) * 2.05 + vec3(away * go * (50.0 + 70.0 * b), go * (a - 0.3) * 130.0);
    v.y += sin(UV1.x * 0.09 - time * 2.4) * 4.0 * (1.0 - go);
    hue = ramp(UV1.x / 100.0 + 0.5 + id * 0.13);
    stroke = vec2(fract(UV1.x / 81.0 + 0.5), UV0.y);
    near = go;
    v.z -= ahead;
    v.xy += bend(ahead);
    world = v;
    face = n;
    POSITION = VIEWPROJECTION_MATRIX * vec4(v, 1.0);
}
