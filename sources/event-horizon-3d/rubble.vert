VARYING vec3 world;
VARYING vec3 face;
VARYING vec3 warm;
VARYING float side;
VARYING float heat;

float hash(float n) { return fract(sin(n * 12.9898 + 4.1) * 43758.5453); }

const float LAP = 6283.1853;    // scene.loop: `time` starts over here
void MAIN()
{
    float i = float(INSTANCE_INDEX) + float(kind) * 5000.0;
    vec3 at;
    float size, life;
    if (kind == 2) {
        life = fall;
        at = fallAt;
        size = 9.0 * smoothstep(0.0, 0.10, fall) * smoothstep(1.0, 0.93, fall);
    } else {
        float pace = kind == 1 ? 0.0035 + hash(i + 0.7) * 0.003 : 0.006 + hash(i + 0.7) * 0.012;
        // A whole number of lives in one lap of `spin`.
        pace = floor(pace * LAP + 0.5) / LAP;
        life = fract(hash(i) + spin * pace);
        // Slow at first, then a rush: 27 radii out to the edge of the disk.
        float r = 10.0 + 17.0 * pow(1.0 - life, 0.8);
        // How far around it has gone since it set out: 8.4 r^-1.5 summed over its life so far (a fit, good to 0.1 rad).
        // Times `spin` instead, the fall inward winds it faster and faster the longer the scene has run.
        float gone = life * (0.0066513 + life * (0.0065097 + life * (-0.0077593 + life * 0.0077612))) * 8.4 / pace;
        float a = hash(i + 0.3) * 6.2831853 - 40.0 * pow(r, -0.5) - gone * (kind == 1 ? 0.35 : 1.0);
        float lift = (hash(i + 0.5) + hash(i + 0.9) - 1.0) * (0.25 + (r - 10.0) * 0.10);
        // The camera sits some 3.5 radii above the disk: these come by at its height.
        if (kind == 1) lift = (1.2 + hash(i + 0.5) * 4.2) * smoothstep(10.0, 18.0, r) * (hash(i + 0.9) > 0.25 ? 1.0 : -0.5);
        at = vec3(cos(a) * r, lift, sin(a) * r) * 10.0;
        float d = r - shock;
        at.y += exp(-d * d * 0.5) * (hash(i + 0.25) - 0.5) * 34.0 * flare;
        size = kind == 1 ? 4.4 + hash(i + 0.6) * 3.0 : 0.9 + pow(hash(i + 0.6), 4.0) * 3.4;
        size *= smoothstep(0.0, 0.06, life) * smoothstep(1.0, 0.9, life);
    }

    // What is behind the hole is hidden by it: its light does not get here.
    vec3 eye = normalize(CAMERA_POSITION);
    float behind = dot(at, eye);
    size *= behind > 0.0 ? 1.0 : smoothstep(52.0, 95.0, length(at - eye * behind));
    // Nothing flies into the lens.
    size *= smoothstep(16.0, 30.0, length(at - CAMERA_POSITION));
    if (size <= 0.0) {
        world = at;
        face = vec3(0.0, 0.0, 1.0);
        warm = vec3(0.0);
        side = 0.0;
        heat = 0.0;
        POSITION = vec4(2.0, 2.0, 2.0, 1.0);
        return;
    }

    vec3 v = VERTEX / 15.0 * size, n = NORMAL;
    if (kind == 0) {
        float w = spin * floor((0.25 + hash(i + 0.8) * 0.8) * 1000.0 + 0.5) * 0.001 + i * 2.4, s = sin(w), c = cos(w);
        v = vec3(v.x * c - v.z * s, v.y, v.x * s + v.z * c); v = vec3(v.x, v.y * c - v.z * s, v.y * s + v.z * c);
        n = vec3(n.x * c - n.z * s, n.y, n.x * s + n.z * c); n = vec3(n.x, n.y * c - n.z * s, n.y * s + n.z * c);
    } else {
        // The near ones roll and sway, but keep a face to the camera.
        float roll = (hash(i + 0.8) - 0.5) * 1.1 + sin(spin * 0.21 + i) * 0.35;
        float yaw = sin(spin * floor((0.23 + hash(i + 0.4) * 0.2) * 1000.0 + 0.5) * 0.001 + i * 1.7) * 0.62, tip = sin(spin * 0.19 + i * 2.9) * 0.42;
        vec3 z = normalize(CAMERA_POSITION - at), x = normalize(eyeRight - z * dot(eyeRight, z)), y = cross(z, x);
        vec3 x1 = x * cos(roll) + y * sin(roll), y1 = y * cos(roll) - x * sin(roll);
        vec3 z2 = z * cos(yaw) + x1 * sin(yaw), x2 = x1 * cos(yaw) - z * sin(yaw);
        vec3 z3 = z2 * cos(tip) + y1 * sin(tip), y3 = y1 * cos(tip) - z2 * sin(tip);
        v = x2 * v.x + y3 * v.y + z3 * v.z;
        n = x2 * n.x + y3 * n.y + z3 * n.z;
        // The tide pulls the thrown one out toward the hole and thins it.
        if (kind == 2) {
            vec3 inward = normalize(vec3(1e-4, 0.0, 0.0) - at);
            float pull = pow(fall, 6.0), along = dot(v, inward);
            v = (v - inward * along) * (1.0 - pull * 0.65) + inward * along * (1.0 + pull * 3.2);
        }
    }
    warm = mix(hueB.rgb, hueA.rgb, life);
    heat = kind == 2 ? pow(fall, 3.0) * 1.6 : pow(life, 6.0) * 1.4;
    side = UV0.y;
    face = n;
    world = at + v;
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
