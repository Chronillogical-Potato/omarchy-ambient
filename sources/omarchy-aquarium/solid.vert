VARYING vec3 world;
VARYING vec3 turned;
VARYING vec3 own;
VARYING vec2 along;

float hash2(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float noise(vec2 p)
{
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash2(i), hash2(i + vec2(1, 0)), f.x), mix(hash2(i + vec2(0, 1)), hash2(i + vec2(1, 1)), f.x), f.y);
}

void MAIN()
{
    vec3 p = VERTEX;
    own = p;
    along = UV0;
    if (kind == 1) {
        // A stone: a ball that has been knocked about.
        vec3 q = p * 1.7 + seed * 7.0;
        float lump = noise(q.xy + q.z) + 0.5 * noise(q.yz * 2.1 - q.x) + 0.35 * noise(q.zx * 4.0 + q.y * 2.0);
        p *= 0.62 + 0.42 * lump;
        p.y = max(p.y, -0.35);
    }
    world = (MODEL_MATRIX * vec4(p, 1.0)).xyz;
    turned = normalize(NORMAL_MATRIX * NORMAL);
    POSITION = MODELVIEWPROJECTION_MATRIX * vec4(p, 1.0);
}
