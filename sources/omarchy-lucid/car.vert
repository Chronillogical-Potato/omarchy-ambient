VARYING vec3 world;
VARYING vec3 turned;
VARYING vec4 trait;
VARYING vec2 spot;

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

// Seven to a block stand at the curbs; the eighth is on its way.
void MAIN()
{
    int k = INSTANCE_INDEX % 8;
    vec2 tile = lot(INSTANCE_INDEX / 8);
    float r = hash(tile * 13.0 + float(k) * 3.7), q = hash(tile * 7.0 - float(k) * 9.1);
    vec2 at; vec2 nose;
    if (k < 7) {
        float slot = (float(k % 4) - 1.5) * 9.5 + (r - 0.5) * 3.0;
        bool east = k >= 4;
        at = east ? vec2(slot, -28.2) : vec2(-28.2, slot);
        nose = east ? vec2(1.0, 0.0) : vec2(0.0, 1.0);
        if (q > 0.80) at.x += 1e4;
        if (r > 0.5) { nose = -nose; }
    } else {
        // Along the avenues, on their own side of the line.
        float go = fract(r + time * floor(90.0 + 60.0 * q) / 6283.1853 * 1.0), side = q < 0.5 ? 1.0 : -1.0;
        at = vec2(-32.0 + side * 2.3, (go - 0.5) * 64.0 * side);
        nose = vec2(0.0, side);
    }
    vec2 center = (tile + 0.5) * 64.0;
    vec3 v = VERTEX * 1.05;
    vec2 right = vec2(nose.y, -nose.x);
    vec2 town = center + at + right * v.x - nose * v.z;
    vec2 nt = right * NORMAL.x - nose * NORMAL.z;
    bend(ahead(town), v.y, vec3(nt.x * way, NORMAL.y, -nt.y * way), world, turned);
    trait = vec4(UV1.x, r, q, k == 7 ? 1.0 : 0.0);
    spot = UV0;
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
