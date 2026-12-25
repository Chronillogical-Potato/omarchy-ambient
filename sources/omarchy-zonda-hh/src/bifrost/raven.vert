VARYING vec3 world;
VARYING vec3 turned;
VARYING vec3 own;

@common
// Hugin and Munin, thought and memory: they fly over the car, a little ahead of it.
void MAIN()
{
    float k = float(INSTANCE_INDEX), s = k < 0.5 ? 1.0 : -1.0, big = 1.35;
    vec3 v = VERTEX, n = NORMAL;
    // They beat their wings, and glide for a while.
    float beat = sin(time * 7.0 + k * 1.9) * (0.25 + 0.75 * smoothstep(-0.3, 0.5, sin(time * 0.43 + k * 2.4)));
    if (UV1.x > 0.5 && UV1.x < 1.5) {
        float a = (beat * 0.75 + 0.14) * (0.45 + 0.75 * UV0.x), z = v.z;
        v.z = z * cos(a); v.y += abs(z) * sin(a);
        n = normalize(vec3(n.x, n.y * cos(a), -sign(z) * sin(a)));
    }
    v.y -= beat * 0.045;
    float bank = sin(time * 0.37 + k * 2.0) * 0.45;
    v.yz = mat2(cos(bank), sin(bank), -sin(bank), cos(bank)) * v.yz;
    float x = 7.5 + 3.5 * sin(time * 0.19 + k * 2.2) - 2.0 * k;
    vec2 m = middle(x);
    world = v * big + vec3(x, m.y + 3.1 + 0.7 * sin(time * 0.31 + k * 1.3) + 0.5 * k, m.x + here.w * 0.6 + s * (1.9 + 1.1 * sin(time * 0.27 + k)));
    turned = n;
    own = vec3(UV0, UV1.x);
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
