VARYING vec3 world;
VARYING vec3 turned;
VARYING vec4 trait;  // part, wall, how the block is seeded, 1 in the mark
VARYING vec2 spot;
VARYING float along;

// How loud the music is at t, from its lowest band (0) to its highest (1).
float heard(float t)
{
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i / 4][i % 4], spectrum[j / 4][j % 4], b - float(i));
}
uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash(vec2 p) { ivec2 i = ivec2(floor(p + 0.5)); return float(scramble(uint(i.x) + scramble(uint(i.y) + 0x3c6ef372u)) >> 8) / 16777216.0; }

// The city is a flat strip: `town` is a place on it, x across and y along. Whoever looks
// stands at `stand`, facing `way`. From `crease` meters ahead of them the strip bends up
// around a cylinder, `angle` far, and goes on straight: at half a turn it hangs overhead.
vec2 ahead(vec2 town) { return way * (town - vec2(0.0, stand)); }
void bend(vec2 at, float high, vec3 n, out vec3 world, out vec3 turned)
{
    float s = at.y - crease, a = clamp(s / radius, 0.0, angle);
    float c = cos(a), q = sin(a), rest = max(s - angle * radius, 0.0);
    vec2 base = s < 0.0 ? vec2(-at.y, 0.0) : vec2(-crease - q * radius - c * rest, (1.0 - c) * radius + q * rest);
    // Up leans back over the street as the street rises.
    vec2 up = vec2(q, c), on = vec2(-c, q);
    world = vec3(at.x, base.y + up.y * high, base.x + up.x * high);
    turned = vec3(n.x, on.y * -n.z + up.y * n.y, on.x * -n.z + up.x * n.y);
}
// Blocks ride on the music and on the wave a click sends down the avenue.
float ride(vec2 tile)
{
    vec2 at = ahead((tile + 0.5) * 64.0);
    float d = length(at), f = (d - wave * 210.0) * 0.016;
    float r = hash(tile + 31.0);
    return heard(fract(r * 7.0)) * (2.0 + 7.0 * r) + exp(-f * f) * exp(-wave * 0.5) * 16.0;
}
// The mark takes three blocks by three, right of the avenue and then left of it.
bool taken(vec2 tile)
{
    float row = mod(tile.y, 12.0);
    return (tile.x >= 0.0 && tile.x < 3.0 && row < 3.0) || (tile.x >= -3.0 && tile.x < 0.0 && row >= 6.0 && row < 9.0);
}
vec2 lot(int i) { return vec2(float(i % 12) - 6.0, floor(stand / 64.0) + way * (float(i / 12) - 3.0)); }

void MAIN()
{
    vec2 tile = mark > 0.5 ? vec2(INSTANCE_INDEX % 2 == 0 ? 1.0 : -2.0, floor((stand / 64.0 + way * 6.0) / 12.0) * 12.0 + float(INSTANCE_INDEX / 2 - 1) * 12.0 + (INSTANCE_INDEX % 2 == 0 ? 1.0 : 7.0)) : lot(INSTANCE_INDEX);
    float gone = mark < 0.5 && taken(tile) ? 1.0 : 0.0;
    vec2 center = (tile + 0.5) * 64.0;
    float seed = hash(tile);
    vec3 v = VERTEX;
    float tall = mark > 0.5 ? 1.12 : 0.86 + 0.30 * seed;
    if (v.y > 0.0) v.y *= tall;
    v.y += ride(tile);
    vec2 at = ahead(center + vec2(v.x, -v.z));
    bend(at, v.y, vec3(NORMAL.x * way, NORMAL.y, NORMAL.z * way), world, turned);
    trait = vec4(UV1, seed, mark);
    spot = UV0;
    along = at.y;
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
    if (gone > 0.5) POSITION = vec4(0.0, 0.0, -2.0, 1.0);
}
