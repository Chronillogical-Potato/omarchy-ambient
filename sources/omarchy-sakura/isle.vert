VARYING vec3 world;
VARYING vec3 turned;

// Shared by all of the scene: the wind, and the mirror. With flip the same
// models are drawn upside down, as the water shows them.
vec3 sway(vec3 p, float flex)
{
    float g = 0.45 + wind * 1.5;
    float slow = sin(time * 0.8 + p.x * 0.05) + 0.5 * sin(time * 1.7 + p.z * 0.11);
    p.x += (slow * 0.55 + wind * 1.4) * flex * flex * 2.4 * g + sin(time * 3.1 + p.y + p.x) * 0.10 * flex * g;
    p.y += sin(time * 1.3 + p.x * 0.12) * 0.40 * flex * flex * g;
    return p;
}
vec3 mirrored(vec3 p)
{
    if (flip < 0.5) return p;
    p.x += sin(p.y * 1.6 + time * 1.5) * (0.12 + 0.016 * p.y) + sin(p.y * 0.55 - time * 0.9 + p.z) * 0.25;
    return vec3(p.x, -p.y, p.z);
}

void MAIN()
{
    world = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
    world.y += sin(world.x * 0.35) * 0.35 + cos(world.z * 0.42 + world.x * 0.2) * 0.35;
    turned = normalize(NORMAL_MATRIX * NORMAL);
    POSITION = VIEWPROJECTION_MATRIX * vec4(mirrored(world), 1.0);
}
