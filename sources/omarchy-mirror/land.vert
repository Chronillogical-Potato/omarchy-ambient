VARYING vec3 world;
VARYING vec3 normal_;
VARYING vec3 spot;
VARYING vec3 cut;

uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash(vec2 p) { ivec2 i = ivec2(floor(p + 0.5)); return float(scramble(uint(i.x) + scramble(uint(i.y) + 0x3c6ef372u)) >> 8) / 16777216.0; }
const float LAP = 6656.0;   // scene.lap: the land starts over after this many meters
// How loud the music is at t, from its lowest band (0) to its highest (1).
float heard(float t)
{
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i / 4][i % 4], spectrum[j / 4][j % 4], b - float(i));
}
// Noise that comes round after `lap` cells along y.
float noise(vec2 p, float lap)
{
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = mod(i.y, lap), b = mod(i.y + 1.0, lap);
    return mix(mix(hash(vec2(i.x, a)), hash(vec2(i.x + 1.0, a)), f.x), mix(hash(vec2(i.x, b)), hash(vec2(i.x + 1.0, b)), f.x), f.y);
}
// How high the rock stands at a place of the land: mesas with steep sides, in steps.
float land(vec2 p)
{
    float a = noise(p * 0.0078125, 52.0) * 0.68 + noise(p * 0.03125 + vec2(7.0, 0.0), 208.0) * 0.22 + noise(p * 0.09375 + vec2(3.0, 0.0), 624.0) * 0.10;
    float h = smoothstep(0.545, 0.575, a) * 13.0 + smoothstep(0.60, 0.625, a) * 15.0 + smoothstep(0.66, 0.68, a) * 17.0;
    return h * (1.0 + 0.10 * noise(p * 0.21875, 1456.0)) + smoothstep(0.50, 0.56, a) * 2.0 * noise(p * 0.15625, 1040.0);
}
// The land lies on the walls of a long room. `wall` 0 is the floor and 1 the ceiling; four
// more open between them, two to a side, as the mirrors close in. All show the same
// place, every other one turned left to right.
float lean(int wall) { return wall == 0 ? 0.0 : wall == 1 ? 3.14159265 : (wall == 2 || wall == 4 ? 0.5 * (1.5707963 + shut) : 3.14159265 - 0.5 * (1.5707963 + shut)) * (wall < 4 ? 1.0 : -1.0); }
float half_(int wall) { return wall < 2 ? shut : 0.5 * (1.5707963 - shut); }
float facing(int wall) { return wall == 0 || wall == 3 || wall == 5 ? 1.0 : -1.0; }
mat2 spin(float a) { return mat2(cos(a), sin(a), -sin(a), cos(a)); }
// x across the wall, y up from it, z ahead.
vec3 hung(vec3 p, int wall)
{
    vec2 q = spin(lean(wall)) * vec2(p.x * facing(wall), p.y - deep);
    q = spin(turned * smoothstep(20.0, 900.0, p.z) * 1.0 + roll) * q;
    return vec3(q, -p.z);
}
vec3 aim(vec3 n, int wall, float z)
{
    vec2 q = spin(turned * smoothstep(20.0, 900.0, z) + roll) * (spin(lean(wall)) * vec2(n.x * facing(wall), n.y));
    return vec3(q, -n.z);
}
float ripple(float z) { float f = (z - wave * 260.0) * 0.012; return exp(-f * f) * exp(-wave * 0.4); }

void MAIN()
{
    int wall = INSTANCE_INDEX;
    float broad = wall < 2 ? 620.0 : 210.0, half__ = half_(wall);
    // Finer in the middle and near; whole cells of the grid, so that it does not crawl.
    float cell = 1100.0 / 130.0;
    float along = VERTEX.y * 1100.0 - 60.0 - mod(stand, cell);
    vec2 place = vec2(sign(VERTEX.x) * pow(abs(VERTEX.x), 1.35) * broad, mod(stand + along, LAP));
    float h = land(place), e = 2.5;
    vec3 n = normalize(vec3(h - land(place + vec2(e, 0.0)), e, h - land(place + vec2(0.0, e))));
    vec3 p = vec3(place.x, h, along);
    world = hung(p, wall);
    normal_ = aim(n, wall, p.z);
    spot = vec3(place, h);
    cut = vec3(p.x, deep - p.y, half__);
    POSITION = half__ < 0.02 ? vec4(0.0, 0.0, -2.0, 1.0) : VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
