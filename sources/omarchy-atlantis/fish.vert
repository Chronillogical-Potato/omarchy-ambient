VARYING vec3 own;
VARYING vec3 world;
VARYING vec3 turned;
VARYING vec4 part;
VARYING vec3 self;

float hash(float n) { return fract(sin(n * 12.9898 + 1.7) * 43758.5453); }

void MAIN()
{
    int id = first + INSTANCE_INDEX;
    // Where it is, where it is heading and how hard it swims: see Flock.
    vec4 at = texelFetch(poses, ivec2(id, 0), 0), way = texelFetch(poses, ivec2(id, 1), 0), how = texelFetch(poses, ivec2(id, 2), 0);
    own = VERTEX;
    part = vec4(UV0, UV1);
    vec3 p = VERTEX, n = NORMAL;
    if (kind == 0) {
        float back = (1.0 - p.x) * 0.5, tail = back * back, wave = (0.05 + 0.16 * how.y) * (0.25 + tail) * back;
        p.z += sin(at.w - back * 3.4) * wave * 1.5 + way.w * tail * 0.42;
        n.x += cos(at.w - back * 3.4) * wave * 2.4 + way.w * back * 0.5;
    } else {
        // A ray flies: the beat runs out along its wings.
        float out_ = abs(p.z), beat_ = at.w * 0.55 - out_ * 1.5 + p.x * 0.5;
        p.y += sin(beat_) * pow(out_, 1.6) * (0.16 + 0.22 * how.y) + out_ * 0.04;
        n.z -= sign(p.z) * cos(beat_) * out_ * 0.45;
        p.z += way.w * max(-p.x - 0.4, 0.0) * 0.30 + sin(time * 0.9 + p.x * 1.5) * 0.05 * max(-p.x - 0.6, 0.0);
    }
    vec3 fore = way.xyz, side = normalize(cross(fore, vec3(0.0, 1.0, 0.0))), up = cross(side, fore);
    float lean = way.w * (kind == 0 ? 0.45 : 0.85);
    vec3 up2 = up * cos(lean) + side * sin(lean), side2 = side * cos(lean) - up * sin(lean);
    world = at.xyz + (fore * p.x + up2 * p.y + side2 * p.z) * how.w * (kind == 0 ? 0.40 : 0.62);
    turned = fore * n.x + up2 * n.y + side2 * n.z;
    self = vec3(hash(float(id)), how.z, fore.y);
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
