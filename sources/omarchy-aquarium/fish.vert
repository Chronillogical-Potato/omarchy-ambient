VARYING vec3 own;
VARYING vec3 world;
VARYING vec3 turned;
VARYING vec4 part;
VARYING vec3 self;

float hash(float n) { return fract(sin(n * 12.9898 + 1.7) * 43758.5453); }

void MAIN()
{
    int id = first + INSTANCE_INDEX;
    vec4 at = texelFetch(poses, ivec2(id, 0), 0), way = texelFetch(poses, ivec2(id, 1), 0), how = texelFetch(poses, ivec2(id, 2), 0);
    own = VERTEX;
    part = vec4(UV0, UV1);
    vec3 p = VERTEX, n = NORMAL;
    float out_ = UV1.x, back = (1.0 - p.x) * 0.5, tail = back * back;
    // The wave of swimming runs down the body and grows toward the tail; what
    // drives it is how hard this one is working. A turn bends all of it.
    float wave = (0.05 + 0.16 * how.y) * (0.25 + tail) * back;
    p.z += sin(at.w - back * 3.4) * wave * 1.5 + way.w * tail * 0.42;
    n.x += cos(at.w - back * 3.4) * wave * 2.4 + way.w * back * 0.5;
    if (UV0.y > 0.5 && UV0.y < 2.5) p.z += sin(at.w - back * 4.4 + UV1.y * 1.6) * 0.07 * out_ * (0.4 + how.y);
    if (UV0.y > 2.5) {
        // Side fins fan while it hangs and fold back when it darts.
        float fan = sin(time * 7.0 + float(id) * 1.7) * 0.35 * clamp(1.3 - how.x, 0.0, 1.0);
        p.z += sign(p.z) * out_ * (0.10 + fan * 0.5 - 0.10 * min(how.x, 2.0));
        p.y += out_ * fan * 0.25;
    }
    vec3 fore = way.xyz, side = normalize(cross(fore, vec3(0.0, 1.0, 0.0))), up = cross(side, fore);
    // It leans into its turns.
    float lean = way.w * 0.45;
    vec3 up2 = up * cos(lean) + side * sin(lean), side2 = side * cos(lean) - up * sin(lean);
    world = at.xyz + (fore * p.x + up2 * p.y + side2 * p.z) * how.w * 0.38;
    turned = fore * n.x + up2 * n.y + side2 * n.z;
    self = vec3(hash(float(id)), how.z, how.y);
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
