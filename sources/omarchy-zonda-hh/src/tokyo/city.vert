VARYING vec3 world;
VARYING vec3 turned;
VARYING vec3 own;   // meters across the front and up, how high the roof is
VARYING vec3 which; // the face (0 the front, 1 the sides, 2 the roof), its number, its row
VARYING float along; // how far ahead

@common
@street
@place
@haze
void MAIN()
{
    // A row of houses on both sides, and towers behind it, one for every other house.
    int i = INSTANCE_INDEX;
    bool back = i >= 66;
    float s = (i & 1) == 0 ? 1.0 : -1.0, lot = back ? 48.0 : LOT, k = floor(here.x / lot) + outwards((back ? i - 66 : i) / 2), x = (k + 0.5) * lot - here.x;
    vec2 f = front(back ? k + 700.0 : k, s);
    float n = mod(k, LAP / lot) + side_(s) + (back ? 1500.0 : 1200.0), h = hash(n), deep = back ? 26.0 : 17.0, wide_ = back ? 24.0 + 14.0 * h : 17.0 + 6.0 * h, high = back ? mix(46.0 + 62.0 * hash(n + 0.125), 4.0, open_(k * lot + 1.0)) : f.y, foot = -34.0;
    high += (back ? 1.5 : 0.8) * heard(fract(h * 7.0)) * step(0.5, h);
    vec3 v = VERTEX;
    float z = back ? 46.0 + 10.0 * h : f.x;
    vec2 t = heading(x);
    world = put(x, vec3(v.x * wide_, 0.0, s * (z + v.z * deep)), t);
    world.y += mix(foot, high, v.y);
    vec3 q = vec3(NORMAL.x, NORMAL.y, NORMAL.z * s);
    turned = vec3(q.x * t.x - q.z * t.y, q.y, q.x * t.y + q.z * t.x);
    own = vec3(NORMAL.z != 0.0 ? v.x * wide_ : v.z * deep, mix(foot, high, v.y), high);
    which = vec3(NORMAL.y > 0.5 ? 2.0 : NORMAL.x != 0.0 ? 1.0 : 0.0, n, back ? 1.0 : 0.0);
    along = x + v.x * wide_;
    // A face that looks away is left out here: where the sky shows through it would be seen.
    POSITION = !mine(x) || dot(turned, CAMERA_POSITION - world) < 0.0 ? vec4(2.0, 2.0, 2.0, 1.0) : VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
