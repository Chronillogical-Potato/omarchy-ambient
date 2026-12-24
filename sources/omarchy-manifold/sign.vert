VARYING vec3 world;
VARYING vec3 normal_;
VARYING float tint;
VARYING vec4 seen;
// The mark, solid, in the middle of every cell: it grows as its cell opens and comes near.
void MAIN()
{
    int i = INSTANCE_INDEX;
    vec4 at = vec4(0.0);
    if (i < 8) at[i / 2] = i % 2 == 0 ? 1.0 : -1.0;
    else { int k = i - 8; at = vec4(float(k & 1), float((k >> 1) & 1), float((k >> 2) & 1), float(k >> 3)) - 0.5; }
    // Those of the 24-cell lie between its corners.
    if (between > 0.5) at = vec4(at.x + at.y, at.x - at.y, at.z + at.w, at.z - at.w) * 0.70710678;
    vec4 p = turn * at; float open = 1.0 / (1.0008 - p.w); vec3 mid = p.xyz * open * 100.0;
    float far = distance(mid, CAMERA_POSITION), size = big * open * smoothstep(60.0, 170.0, far) * smoothstep(9.0, 5.0, open) * (1.0 + 0.10 * kick);
    vec3 look = normalize(CAMERA_POSITION - mid), right = normalize(cross(vec3(0.0, 1.0, 0.0), look)), up = cross(look, right);
    // It faces whoever looks, but for a slow sway.
    float a = 0.55 * sin(time * 0.3 + float(i) * 1.7), b = 0.30 * sin(time * 0.23 + float(i));
    vec3 f = normalize(look + right * a + up * b); right = normalize(cross(up, f)); up = cross(f, right);
    mat3 m = mat3(right, up, f);
    world = mid + m * VERTEX * size; normal_ = m * NORMAL;
    tint = atan(at.y, at.x) * 0.95493 + at.w * 1.6 + at.z * 0.8 + 1.5;
    seen = VIEWPROJECTION_MATRIX * vec4(world, 1.0); POSITION = seen;
    seen.y *= NDC_Y_UP;
}
