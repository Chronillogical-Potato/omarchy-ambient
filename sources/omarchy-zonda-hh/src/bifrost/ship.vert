VARYING vec3 world;
VARYING vec3 turned;
VARYING vec3 own;
VARYING vec2 spot;
VARYING vec3 lamps;

@common
// Skidbladnir and her sisters: ships that have the wind wherever they go, in the air too.
// They sail the way the car goes, and it overtakes them.
void MAIN()
{
    int i = INSTANCE_INDEX;
    float k = float(i), side = (i & 1) == 0 ? 1.0 : -1.0, h = hash(k * 3.0 + 0.5), x = mod(k * 148.0 - sailed, 592.0) - 296.0;
    float roll_ = sin(time * 0.7 + k * 2.0) * 0.06, nose = sin(time * 0.5 + k) * 0.04, big = 0.85 + 0.35 * h;
    vec3 v = VERTEX * big, n = NORMAL;
    if (UV1.x > 0.5 && UV1.x < 1.5) v.x += sin(time * 2.1 + VERTEX.y * 0.8 + VERTEX.z * 0.5 + k) * 0.10 * big;
    mat2 a = mat2(cos(roll_), sin(roll_), -sin(roll_), cos(roll_)), b = mat2(cos(nose), sin(nose), -sin(nose), cos(nose));
    v.yz = a * v.yz; n.yz = a * n.yz;
    v.xy = b * v.xy; n.xy = b * n.xy;
    vec2 m = middle(x + v.x);
    world = vec3(x + v.x, m.y + 2.6 + 3.0 * h + sin(time * 0.4 + k * 1.7) * 0.8 + v.y, m.x + side * (25.0 + 16.0 * h) + v.z);
    turned = n;
    own = vec3(UV1, k);
    spot = UV1.x > 1.5 && UV1.x < 2.5 ? vec2(UV0.y, UV0.x) : UV0;
    lamps = neon(world, n) * 1.2;
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
