VARYING vec3 world;
VARYING vec3 normal_;
VARYING vec3 spot;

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

// Islands that came loose: in the way of whoever flies, but never in their face.
void MAIN()
{
    float k = float(INSTANCE_INDEX), pitch_ = 1040.0 / 52.0;
    float r = floor(stand / pitch_) + k, id = mod(r, floor(LAP / pitch_));
    float a = hash(vec2(id, 1.0)), b = hash(vec2(id, 2.0)), c = hash(vec2(id, 3.0)), d = hash(vec2(id, 4.0));
    float z = r * pitch_ - stand + (a - 0.5) * 14.0;
    float size = mix(2.0, 9.5, d * d * d) * (0.35 + 0.65 * loose);
    float t = b * 6.2832 + sin(time * 0.05 + a * 9.0) * 0.5, far = mix(20.0, 66.0, sqrt(c)) + size;
    vec3 v = VERTEX * size * vec3(1.0, 1.0 + 0.7 * a, 0.8 + 0.5 * b);
    float y = a * 6.2832 + time * floor(20.0 + 60.0 * b) * 0.001, tip = (c - 0.5) * 1.0 + sin(time * 0.3 + b * 9.0) * 0.12;
    mat3 turn = mat3(cos(y), 0.0, sin(y), 0.0, 1.0, 0.0, -sin(y), 0.0, cos(y)) * mat3(1.0, 0.0, 0.0, 0.0, cos(tip), sin(tip), 0.0, -sin(tip), cos(tip));
    mat2 q = spin(turned * smoothstep(20.0, 900.0, z) + roll);
    vec3 at = vec3(cos(t) * far * 1.25, sin(t) * far * 0.72 + sin(time * 0.4 + id) * 1.2, -z);
    world = at + turn * v;
    world.xy = q * world.xy;
    normal_ = turn * NORMAL;
    normal_.xy = q * normal_.xy;
    spot = VERTEX * size;
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
