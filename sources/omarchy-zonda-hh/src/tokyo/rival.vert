VARYING vec3 world;
VARYING vec3 own;
VARYING vec4 which; // the hue, the brakes, the nitro, the kind of piece
VARYING vec2 spot;
VARYING vec3 lamps;

@common
@place
// Seven rivals, then the same upside down, as the wet road shows them.
void MAIN()
{
    int i = INSTANCE_INDEX % 7;
    float under = INSTANCE_INDEX < 7 ? 1.0 : -1.0;
    vec4 a = i < 4 ? castA[i] : castA2[i - 4], b = i < 4 ? castB[i] : castB2[i - 4];
    vec3 v = VERTEX;
    // The body leans, the wheels stay on the road.
    if (UV1.x != 1.0) v.y += v.z * b.z + 0.012 * sin(time * 31.0 + float(i) * 2.0);
    float c = cos(a.z), s = sin(a.z);
    v = vec3(v.x * c - v.z * s, v.y * under, v.x * s + v.z * c);
    world = put(a.x, vec3(0.0, 0.0, a.y), heading(a.x));
    vec2 t = heading(a.x);
    world += vec3(v.x * t.x - v.z * t.y, v.y, v.x * t.y + v.z * t.x);
    // On a slope it goes with the road.
    world.y += middle(a.x + v.x).y - middle(a.x).y;
    if (b.w * game < 0.02 || abs(a.x) > 300.0) world.y = -500.0;
    own = VERTEX;
    which = vec4(a.w, b.x, b.y, UV1.x);
    spot = UV0;
    lamps = neon(world, vec3(0.0, 0.7, 0.7 * sign(v.z)));
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
