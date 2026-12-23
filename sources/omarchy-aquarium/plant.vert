VARYING vec3 world;
VARYING vec4 leaf;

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

// How loud the music is at t, from its lowest band (0) to its highest (1).
float heard(float t)
{
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i / 4][i % 4], spectrum[j / 4][j % 4], b - float(i));
}

void MAIN()
{
    float i = float(INSTANCE_INDEX), clump = floor(i / 9.0), u = hash(clump + 0.21), v = hash(clump + 0.63);
    // Tall at both ends and low in the middle, where the mark stands.
    float side = mod(clump, 2.0) * 2.0 - 1.0;
    float x = side * mix(3.5, wide + 3.0, pow(u, 0.75)), z = kind == 0 ? mix(-21.0, -13.0, v) : mix(-19.0, -7.5, v * v);
    vec2 at = vec2(x, z) + (vec2(hash(i + 0.1), hash(i + 0.17)) - 0.5) * vec2(3.4, 2.6);
    float low = smoothstep(2.0, 15.0, abs(at.x - stand.x + 1.0));
    float tall = kind == 0 ? mix(7.0, 19.0, low) : mix(2.6, 10.5, low);
    tall *= 0.72 + 0.42 * hash(i + 0.7);
    // Not on the path and not through the tree.
    float bed = smoothstep(0.10, 0.25, bank(at));
    if (kind == 1) bed *= smoothstep(2.4, 4.5, length((at - vec2(-10.5, -6.0)) * vec2(1.0, 0.8)));
    tall *= bed;
    float a = hash(i + 0.4) * 6.2832, h = VERTEX.y;
    vec2 spin = vec2(cos(a), sin(a));
    float wide_ = kind == 0 ? 0.27 * sqrt(max(1.0 - h * 0.92, 0.0)) : 1.0;
    vec3 p = vec3(VERTEX.x * spin.x - VERTEX.z * spin.y, 0.0, VERTEX.x * spin.y + VERTEX.z * spin.x) * wide_ * step(0.02, bed);
    float lean = h * h * (kind == 0 ? 2.6 : 0.9);
    vec2 bow = vec2(cos(a * 3.0), sin(a * 3.0) * 0.6) * lean;
    float wave = sin(time * 0.75 + clump * 1.7 - h * 2.6) * h * (kind == 0 ? 1.0 : 0.38) + sin(time * 1.4 + i - h * 5.0) * 0.16 * h;
    // Music runs up them.
    wave += heard(h) * h * 0.55 * sin(clump * 2.0 + time * 2.0);
    world = vec3(at.x, ground(at) - 0.2, at.y) + p + vec3(bow.x + wave, h * tall, bow.y);
    // Ribbons lie along the surface.
    world.y = min(world.y, 10.6 + h);
    leaf = vec4(kind == 0 ? VERTEX.x : UV0.x, h, hash(clump + 0.9), kind == 0 ? 0.0 : UV0.y);
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
