VARYING vec2 spot;
const float LAP = 6283.1853;    // scene.loop: `time` starts over here
VARYING vec3 world;
VARYING float what;

float hash(float n) { return fract(sin(n * 12.9898 + 1.7) * 43758.5453); }

// The lay of the land: a path of sand winds in between two planted banks.
float bank(vec2 p)
{
    float off = p.x - 3.2 * sin(p.y * 0.16 + 0.9) - 1.5;
    return smoothstep(1.6, 9.5, abs(off)) * (off < 0.0 ? 1.0 : 0.72);
}
float ground(vec2 p)
{
    return -10.4 - p.y * 0.075 + bank(p) * (4.3 + 0.7 * sin(p.x * 0.45 + p.y * 0.3) + 0.4 * sin(p.y * 0.7 - p.x * 0.2));
}

void MAIN()
{
    float i = float(INSTANCE_INDEX), a = hash(i), b = hash(i + 0.31), c = hash(i + 0.67), size;
    if (INSTANCE_INDEX < 48) {
        // Flakes of food.
        what = 2.0;
        vec4 now = texelFetch(poses, ivec2(INSTANCE_INDEX, 3), 0);
        world = now.xyz;
        size = 0.13 * step(0.01, now.w) * (0.4 + 0.6 * now.w) * (0.7 + 0.6 * a);
    } else if (INSTANCE_INDEX < 190) {
        // Air: a string from beside the mark, one from the wood, and pearls from the leaves.
        what = 1.0;
        float t = fract(b + time * floor((0.075 + 0.05 * c) * LAP + 0.5) / LAP), from = a < 0.45 ? 0.0 : a < 0.70 ? 1.0 : 2.0;
        vec2 at = from < 0.5 ? vec2(stand.x + 7.4, stand.z + 1.0) : from < 1.5 ? vec2(-14.5, -9.0) : vec2((hash(i + 0.9) * 2.0 - 1.0) * wide, mix(-17.0, 2.0, hash(i + 0.11)));
        float bed = ground(at);
        world = vec3(at.x + sin(time * 2.6 + i + t * 11.0) * 0.28 * t + (c - 0.5) * 0.7, mix(bed + 0.4, 12.5, t), at.y + cos(time * 2.1 + i * 2.0) * 0.2 * t);
        size = (from > 1.5 ? 0.05 : 0.07 + 0.15 * c * c) * (0.6 + 0.7 * t) * step(c, 0.45 + 0.55 * load) * smoothstep(0.0, 0.03, t);
    } else {
        what = 0.0;
        world = vec3((fract(a + time * floor(0.003 * (b - 0.5) * LAP + 0.5) / LAP) - 0.5) * 2.0 * wide, (fract(b + sin(time * 0.05 + i) * 0.03) - 0.5) * 22.0, mix(-20.0, 14.0, c));
        size = 0.022 + 0.024 * hash(i + 0.5);
    }
    vec3 right = normalize(cross(CAMERA_DIRECTION, vec3(0.0, 1.0, 0.0))), up = cross(right, CAMERA_DIRECTION);
    spot = VERTEX.xy * 0.02;
    POSITION = VIEWPROJECTION_MATRIX * vec4(world + (right * spot.x + up * spot.y) * size, 1.0);
}
