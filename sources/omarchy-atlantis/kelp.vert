VARYING vec3 world;
VARYING vec2 leaf;

float hash(float n) { return fract(sin(n * 12.9898 + 1.7) * 43758.5453); }

void MAIN()
{
    float i = float(INSTANCE_INDEX), h = VERTEX.y, clump = floor(i / 9.0);
    // At the feet of the columns and along both sides, never on the way in.
    float side = mod(clump, 2.0) * 2.0 - 1.0;
    vec3 at = vec3(side * mix(34.0, 92.0, hash(clump + 0.3)), -0.5, mix(-80.0, 24.0, hash(clump + 0.8))) + vec3(hash(i) - 0.5, 0.0, hash(i + 0.4) - 0.5) * 8.0;
    float tall = 8.0 + 24.0 * hash(i + 0.7) * mix(0.5, 1.2, hash(clump + 0.5));
    float sway = sin(time * 0.7 + clump + h * 2.6) * 0.7 + sin(time * 1.1 + i + h * 4.0) * 0.3;
    float turn = hash(i + 0.2) * 3.1416 + h * 2.0;
    float wide = (0.75 + 0.35 * sin(h * 26.0 + i)) * (1.0 - h * h * 0.9);
    world = at + vec3(sway * h * h * 6.0 + cos(turn) * VERTEX.x * wide, h * tall, sin(turn) * VERTEX.x * wide + sway * h * 2.0);
    leaf = vec2(VERTEX.x, h);
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
