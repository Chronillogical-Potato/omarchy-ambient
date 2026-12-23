VARYING vec3 world;
VARYING vec3 blade;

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
    float i = float(INSTANCE_INDEX), a = hash(i) * 6.2832;
    vec2 at = vec2((hash(i + 0.37) * 2.0 - 1.0) * (wide + 5.0), mix(12.0, -24.0, pow(hash(i + 0.71), 1.25)));
    float bed = smoothstep(0.07, 0.20, bank(at) + (hash(i + 0.5) - 0.5) * 0.07);
    float tall = (0.42 + 0.45 * hash(i + 0.9)) * bed * mix(0.9, 1.3, smoothstep(0.3, 1.0, bank(at)));
    vec2 spin = vec2(cos(a), sin(a));
    vec3 p = vec3(VERTEX.x * spin.x - VERTEX.z * spin.y, VERTEX.y, VERTEX.x * spin.y + VERTEX.z * spin.x);
    p *= vec3(tall, tall, tall);
    float sway = sin(time * 1.3 + at.x * 0.45 + at.y * 0.3) * 0.16 + sin(time * 2.3 + i) * 0.05;
    p.xz += (vec2(sway, sway * 0.4)) * p.y * VERTEX.y;
    world = vec3(at.x, ground(at) - 0.05, at.y) + p;
    blade = vec3(VERTEX.y, hash(i + 0.13), bed);
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
