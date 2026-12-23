VARYING vec3 world;
VARYING float green;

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
    vec2 p = VERTEX.xz * vec2(wide + 14.0, 1.0);
    world = vec3(p.x, ground(p), p.y);
    green = bank(p);
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
