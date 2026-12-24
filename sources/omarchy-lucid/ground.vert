VARYING vec3 world;
VARYING vec3 turned;
VARYING vec2 spot;
VARYING vec2 tile;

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
    tile = lot(INSTANCE_INDEX);
    vec2 at = ahead((tile + 0.5) * 64.0 + vec2(VERTEX.x, -VERTEX.z));
    bend(at, 0.0, vec3(0.0, 1.0, 0.0), world, turned);
    spot = UV0;
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
