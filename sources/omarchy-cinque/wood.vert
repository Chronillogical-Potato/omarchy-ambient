VARYING vec3 world;
VARYING vec3 turned;
VARYING vec2 spot;
VARYING vec2 kind;
VARYING vec3 own;

// The wind, and a tree that is being shaken; in the tree's own units.
vec3 sway(vec3 p, float flex)
{
    float g = 0.35 + wind * 1.2, slow = sin(time * 0.8 + p.x * 0.05) + 0.5 * sin(time * 1.7 + p.z * 0.11);
    p.x += (slow * 0.45 + wind * 1.0) * flex * flex * 2.0 * g + sin(time * 3.1 + p.y + p.x) * 0.10 * flex * g;
    p.y += sin(time * 1.3 + p.x * 0.12) * 0.35 * flex * flex * g;
    p += vec3(sin(time * 31.0 + p.y * 0.2), 0.4 * sin(time * 27.0), cos(time * 29.0 + p.y * 0.2)) * shaken * flex * 0.55;
    return p;
}

void MAIN()
{
    own = VERTEX;
    VERTEX = sway(VERTEX, UV0.x);
    world = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
    turned = mat3(MODEL_MATRIX) * NORMAL;
    spot = UV0;
    kind = vec2(0.0);
}
