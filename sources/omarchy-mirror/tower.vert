VARYING vec3 world;
VARYING vec3 normal_;
VARYING vec4 trait;  // which house, kind, height of the tower, how open it stands
VARYING vec2 spot;   // meters along the face and up
VARYING vec3 cut;    // across the wall, how far from the middle of the room, half the mirror's angle
VARYING float roof;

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

// Whether a ball of radius r at c is wholly outside the view.
bool unseen(vec3 c, float r)
{
    vec4 q = VIEWPROJECTION_MATRIX * vec4(c, 1.0);
    vec3 x = vec3(VIEWPROJECTION_MATRIX[0][0], VIEWPROJECTION_MATRIX[1][0], VIEWPROJECTION_MATRIX[2][0]);
    vec3 y = vec3(VIEWPROJECTION_MATRIX[0][1], VIEWPROJECTION_MATRIX[1][1], VIEWPROJECTION_MATRIX[2][1]);
    return q.w < -r || abs(q.x) - q.w > r * sqrt(dot(x, x) + 1.0) || abs(q.y) - q.w > r * sqrt(dot(y, y) + 1.0);
}

void MAIN()
{
    // Two pieces to a tower: its base, and a narrower one that goes on up.
    int i = INSTANCE_INDEX / 2, tier = INSTANCE_INDEX % 2, wall, col, row, cols;
    int broad = 46 * 42 * 2;
    if (i < broad) { cols = 46; wall = i / (46 * 42); i = i % (46 * 42); }
    else { i -= broad; cols = 16; wall = 2 + i / (16 * 42); i = i % (16 * 42); }
    col = i % cols; row = i / cols;
    float r = mod(floor(stand / 26.0) + float(row) - 2.0, LAP / 26.0);
    vec2 lot = vec2(float(col - cols / 2), r);
    vec2 place = (lot + 0.5) * 26.0;
    float seed = hash(lot), more = hash(lot + vec2(91.0, 0.0));
    float ahead_ = (floor(stand / 26.0) + float(row) - 2.0 + 0.5) * 26.0 - stand;
    float half__ = half_(wall);
    // One of a wall that is shut, a second piece that is not there, or out of sight: known before any of the dear work.
    if (half__ < 0.02 || (tier == 1 && more < 0.35) || unseen(hung(vec3(place.x, 44.0, ahead_), wall), 80.0)) {
        world = normal_ = cut = vec3(0.0);
        trait = vec4(0.0);
        spot = vec2(0.0);
        roof = 0.0;
        POSITION = vec4(0.0, 0.0, -2.0, 1.0);
        return;
    }

    float district = noise(place * 0.0078125 + vec2(19.0, 0.0), 52.0);
    float tall = 8.0 + 26.0 * seed * seed + 62.0 * smoothstep(0.42, 0.85, district) * pow(more, 1.4);
    // The way stays clear, with a few that lean into it.
    tall = min(tall, mix(40.0, 84.0, smoothstep(12.0, 70.0, abs(place.x))));
    float rock = land(place);
    float stand_ = smoothstep(5.0, 1.0, rock);
    // Some were left on top of the rock.
    if (rock > 11.0 && seed > 0.86) { stand_ = 1.0; tall = 9.0 + 12.0 * more; }
    tall += heard(fract(seed * 7.0)) * (4.0 + 16.0 * more) + ripple(ahead_) * 26.0;
    tall = min(tall, 90.0 - rock);
    vec2 wide = vec2(9.0 + 9.0 * hash(lot + 7.0), 9.0 + 9.0 * hash(lot + vec2(0.0, 13.0)));
    float base = 0.0;
    if (tier == 1) { base = tall; tall *= 0.16 + 0.30 * more; wide *= 0.42 + 0.35 * seed; tall = min(tall, 93.0 - base - rock); }
    if (tall < 0.5) stand_ = 0.0;

    vec3 v = VERTEX * 0.01;
    vec3 p = vec3(place.x + v.x * wide.x, rock * 0.96 + base + (v.y + 0.5) * tall * stand_, ahead_ - v.z * wide.y);
    if (tier == 0) p.y -= (0.5 - v.y) * 6.0;
    world = hung(p, wall);
    normal_ = aim(vec3(NORMAL.x, NORMAL.y, -NORMAL.z), wall, p.z);
    roof = NORMAL.y;
    trait = vec4(floor(seed * 997.0), floor(more * 5.0), base + tall, smoothstep(-6.0, 45.0, p.y));
    spot = vec2((abs(NORMAL.x) > 0.5 ? v.z * wide.y : v.x * wide.x), base + (v.y + 0.5) * tall);
    if (abs(NORMAL.y) > 0.5) spot = v.xz * wide;
    cut = vec3(p.x, deep - p.y, half__);
    POSITION = stand_ < 0.01 ? vec4(0.0, 0.0, -2.0, 1.0) : VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
