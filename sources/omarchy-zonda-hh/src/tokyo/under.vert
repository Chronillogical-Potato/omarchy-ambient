VARYING vec2 spot;
VARYING vec4 which;
VARYING float far;

@track
@place
// What a rival leaves on the road: its shadow and the light under it.
void MAIN()
{
    int i = INSTANCE_INDEX;
    vec4 a = i < 4 ? castA[i] : castA2[i - 4], b = i < 4 ? castB[i] : castB2[i - 4];
    vec3 v = VERTEX * vec3(5.6, 0.0, 2.6) + vec3(-1.0, 0.0, 0.0);
    float c = cos(a.z), s = sin(a.z);
    vec2 t = heading(a.x);
    vec3 p = put(a.x, vec3(v.x * c - v.z * s, 0.0, a.y + v.x * s + v.z * c), t);
    p.y = middle(p.x).y + 0.03;
    if (b.w * game < 0.02 || abs(a.x) > 260.0) p.y = -500.0;
    spot = v.xz;
    which = vec4(a.w, b.x, b.y, b.w);
    far = distance(p, CAMERA_POSITION);
    POSITION = VIEWPROJECTION_MATRIX * vec4(p, 1.0);
}
