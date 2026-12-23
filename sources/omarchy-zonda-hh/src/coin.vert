VARYING vec3 world;
VARYING vec3 turned;
VARYING vec2 own;
VARYING vec3 lamps;
VARYING vec2 shine;

@common
void MAIN()
{
    // Omarchy marks to pick up, one for each of the places around the car, then those
    // just picked, on their way to the counter. The second half is what the wet mirrors.
    int i = INSTANCE_INDEX % 32;
    float under = INSTANCE_INDEX < 32 ? 1.0 : -1.0, k = floor(here.x / COIN) + float(i) - 2.0, x = k * COIN - here.x, z, y = 0.98, size = 0.098 * game, a = time * 2.3 + k * 0.45;
    float flight = 0.0;
    shine = vec2(0.0, under);
    if (i < 24) {
        z = coin(k);
        if (z > 90.0 || ((int(taken) >> i) & 1) == 1) size = 0.0;
        y += 0.10 * sin(time * 2.0 + k) + 0.06 * kick;
        // They come up out of the road far ahead, and are gone behind the camera.
        size *= smoothstep(235.0, 170.0, x) * step(CAMERA_POSITION.x - 40.0, x);
    } else {
        // How far along it is (0..1), how far aside it was, how it stood, 1 if there is one.
        vec4 p = i < 28 ? picks[i - 24] : picks2[i - 28];
        flight = p.x;
        z = p.y;
        x = 1.6;
        a = p.z;
        size *= p.w * under;
        if (under < 0.0) size = 0.0;
        shine.x = 0.4 + 0.6 * flight;
    }
    vec2 m = middle(x);
    if (i >= 24) m = vec2(0.0);
    vec3 at = vec3(x, y * under + m.y, z + m.x);
    if (i >= 24) {
        // Up over the car first, then to its place on the counter, turning ever slower
        // until it faces whoever looks and is the size of the one drawn there.
        float e = flight * flight * (3.0 - 2.0 * flight), s = 1.0 - flight, face = atan(CAMERA_POSITION.z - purse.z, purse.x - CAMERA_POSITION.x);
        at = mix(at, purse.xyz, e) + vec3(0.0, 1.5 * s * s * flight * 3.0, 0.0);
        a = face + (mod(a - face, 6.2831853) + 6.2831853) * s * s;
        // Small soon, or a row of them would hide the road.
        size = mix(size, purse.w * step(0.0001, size), 1.0 - s * s * s);
    }
    vec3 across = vec3(sin(a), 0.0, cos(a)), front = vec3(-cos(a), 0.0, sin(a));
    // Turned over as it shows its back, so that it reads the right way from there too.
    float side = dot(front, CAMERA_POSITION - at) < 0.0 ? -1.0 : 1.0;
    own = VERTEX.xy;
    VERTEX = at + size * (across * VERTEX.x * side + vec3(0.0, under * VERTEX.y, 0.0) + front * VERTEX.z);
    turned = across * NORMAL.x * side + vec3(0.0, under * NORMAL.y, 0.0) + front * NORMAL.z;
    if (size < 0.004) VERTEX = vec3(0.0, -500.0, 0.0);
    world = VERTEX;
    lamps = neon(world, turned);
    POSITION = VIEWPROJECTION_MATRIX * vec4(VERTEX, 1.0);
}
