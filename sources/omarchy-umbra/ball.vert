VARYING vec3 world;
VARYING vec3 normal_;
VARYING vec3 body;
VARYING vec4 trait;  // which one, what it is, how big, how rich its patch is
VARYING vec4 seen;

uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash(vec2 p) { ivec2 i = ivec2(floor(p + 0.5)); return float(scramble(uint(i.x) + scramble(uint(i.y) + 0x3c6ef372u)) >> 8) / 16777216.0; }
uint at3(vec3 p) { ivec3 i = ivec3(floor(p + 0.5)); return scramble(uint(i.x) * 0x9e3779b1u + uint(i.y) * 0x85ebca77u + uint(i.z) * 0xc2b2ae3du + 0x3c6ef372u); }
vec3 three(uint h) { return vec3(float(h & 1023u), float((h >> 10) & 1023u), float((h >> 20) & 1023u)) / 1023.0; }
// How loud the music is at t, from its lowest band (0) to its highest (1).
float heard(float t)
{
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i / 4][i % 4], spectrum[j / 4][j % 4], b - float(i));
}
const float LAP = 1536.0;   // scene.lap: everything starts over after this many meters
const float PITCH = 48.0;   // a world every so many
// Noise that comes round after `lap` cells along y.
float noise(vec2 p, float lap)
{
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = mod(i.y, lap), b = mod(i.y + 1.0, lap);
    return mix(mix(hash(vec2(i.x, a)), hash(vec2(i.x + 1.0, a)), f.x), mix(hash(vec2(i.x, b)), hash(vec2(i.x + 1.0, b)), f.x), f.y);
}
// The ground: a crust that swells to both sides and falls away in the distance, as on a small world.
float ground(float x, float ahead)
{
    float s = mod(stand + ahead, LAP);
    float wide = smoothstep(6.0, 70.0, abs(x));
    float h = noise(vec2(x, s) / 48.0, 32.0) * 16.0 * wide + abs(noise(vec2(x, s) / 12.0, 128.0) - 0.5) * mix(2.4, 7.0, wide) + noise(vec2(x, s) / 4.0, 384.0) * 0.9;
    return h - 13.0 - ahead * ahead / 2300.0;
}
// Which world stands in place k, ahead of whoever flies: where, and how big.
int whose(int k) { return int(mod(float(k), 32.0)); }
vec4 globe(int k)
{
    int id = whose(k);
    float n = float(id), a = hash(vec2(n, 1.0)), b = hash(vec2(n, 2.0)), c = hash(vec2(n, 3.0)), d = hash(vec2(n, 4.0));
    bool big = id % 4 == 1;
    float size = big ? mix(24.0, 42.0, a) : id % 4 == 3 ? mix(10.0, 17.0, a) : mix(4.5, 9.0, a);
    float side = (big ? (id / 4) % 2 == 0 : hash(vec2(n, 5.0)) > 0.5) ? 1.0 : -1.0;
    float x = side * (size + 11.0 + (big ? 16.0 : 48.0) * b * b), y = big ? mix(-16.0, 12.0, c) : mix(4.0, 46.0, c);
    float ahead = float(k) * PITCH - stand + (d - 0.5) * 24.0;
    y += sin(time * 0.21 + n) * 1.2 - ahead * ahead / 9000.0;
    return vec4(x, y, -ahead, size);
}
const int LINKS = 26, STALKS = 72, PILLARS = 10;
// The tendrils: some tie one world to another, some grow from the ground and curl, and
// the great ones hold up the dark. t goes from one end (0) to the other (1).
vec3 path(int i, float t)
{
    int from = int(floor(stand / PITCH));
    if (i < LINKS) {
        int k = from - 1 + i / 2;
        vec4 a = globe(k), b = globe(k + 1 + i % 2);
        float n = float(whose(k)) + 40.0 * float(i % 2), h = hash(vec2(n, 11.0)), g = hash(vec2(n, 12.0));
        vec3 bend = (a.xyz + b.xyz) * 0.5;
        // Those that cross the way go high over it.
        bend.y = a.x * b.x < 0.0 ? 66.0 + 34.0 * h : bend.y + (h - 0.35) * 70.0;
        bend.x += (g - 0.5) * 30.0 * step(0.0, a.x * b.x);
        vec3 p = mix(mix(a.xyz, bend, t), mix(bend, b.xyz, t), t);
        float free = t * (1.0 - t) * 4.0;
        return p + vec3(sin(t * 11.0 + n + time * 0.35), cos(t * 9.0 + n * 2.0 + time * 0.28), sin(t * 7.0 + n * 3.0)) * (1.2 + 2.6 * g) * free;
    }
    i -= LINKS;
    if (i < STALKS) {
        float row = floor(stand / 24.0) + float(i / 4) - 1.0, n = mod(row, 64.0) * 4.0 + float(i % 4);
        float a = hash(vec2(n, 21.0)), b = hash(vec2(n, 22.0)), c = hash(vec2(n, 23.0)), d = hash(vec2(n, 24.0));
        float ahead = (row + a) * 24.0 - stand, side = i % 2 == 0 ? 1.0 : -1.0;
        float x = side * (8.0 + 60.0 * b * b), tall = mix(5.0, 24.0, c * c) * (0.8 + 0.4 * smoothstep(8.0, 40.0, abs(x)));
        vec3 base = vec3(x, ground(x, ahead) - 1.0, -ahead);
        float lean = (d - 0.5) * 0.8 + sin(time * 0.31 + n) * 0.05, straight = min(t / 0.6, 1.0), wound = max(t - 0.6, 0.0) / 0.4;
        vec3 out_ = normalize(vec3(d > 0.5 ? 1.0 : -1.0, 0.0, (a - 0.5) * 1.6));
        vec3 p = base + vec3(0.0, tall * straight, 0.0) + out_ * lean * tall * 0.35 * straight * straight;
        float r0 = tall * 0.20, r = r0 * (1.0 - 0.72 * wound), turn = wound * mix(3.5, 8.0, b);
        return p + (out_ * (r0 - cos(turn) * r) + vec3(0.0, sin(turn) * r, 0.0));
    }
    i -= STALKS;
    float row = floor(stand / 96.0) + float(i / 2), n = mod(row, 16.0) * 2.0 + float(i % 2);
    float a = hash(vec2(n, 31.0)), b = hash(vec2(n, 32.0)), ahead = (row + a) * 96.0 - stand, side = i % 2 == 0 ? 1.0 : -1.0;
    float x = side * mix(74.0, 128.0, b);
    return vec3(x + sin(t * 4.0 + n) * 9.0 - side * t * t * 34.0, mix(ground(x, ahead) - 8.0, 150.0, t), -ahead + cos(t * 3.0 + n) * 8.0);
}
vec4 seen_(vec3 p) { return VIEWPROJECTION_MATRIX * vec4(p, 1.0); }
float noise3(vec3 p)
{
    vec3 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float n[8];
    for (int k = 0; k < 8; ++k) n[k] = float(at3(i + vec3(float(k & 1), float((k >> 1) & 1), float(k >> 2))) >> 8) / 16777216.0;
    return mix(mix(mix(n[0], n[1], f.x), mix(n[2], n[3], f.x), f.y), mix(mix(n[4], n[5], f.x), mix(n[6], n[7], f.x), f.y), f.z);
}
float lump(vec3 p) { return noise3(p * 1.7) * 0.6 + abs(noise3(p * 4.3) - 0.5) * 0.5 + noise3(p * 9.0) * 0.12; }

void MAIN()
{
    // part 0: worlds, 1: beads on the tendrils, 2: stones adrift.
    int i = INSTANCE_INDEX;
    vec3 at, v = normalize(VERTEX); float size, id, kind, rough = 0.10;
    if (part < 0.5) {
        int k = int(floor(stand / PITCH)) - 1 + i, w = whose(k);
        vec4 g = globe(k);
        id = float(w); at = g.xyz; size = g.w;
        kind = w % 4 == 1 ? 0.0 : hash(vec2(id, 6.0)) > 0.45 ? 1.0 : 0.0;
        rough = kind > 0.5 ? 0.05 : 0.17;
        float y = time * floor(8.0 + 20.0 * hash(vec2(id, 7.0))) * 0.001;
        v.xz = mat2(cos(y), sin(y), -sin(y), cos(y)) * v.xz;
        size *= 1.0 + 0.025 * kick;
    } else if (part < 1.5) {
        int limb = i < 60 ? i % LINKS : LINKS + i - 60;
        float t = i < 60 ? 0.12 + 0.76 * hash(vec2(float(i), 41.0)) : 1.0;
        at = path(limb, t);
        id = 100.0 + float(i); kind = 2.0;
        size = i < 60 ? mix(0.9, 3.4, pow(hash(vec2(float(i), 42.0)), 3.0)) : mix(0.4, 1.1, hash(vec2(float(i), 42.0)));
        size *= 1.0 + 0.5 * heard(hash(vec2(float(i), 43.0)));
        rough = 0.0;
    } else {
        float n = float(i), a = hash(vec2(n, 51.0)), b = hash(vec2(n, 52.0)), c = hash(vec2(n, 53.0)), d = hash(vec2(n, 54.0));
        float ahead = mod(a * 384.0 - stand, 384.0) - 6.0, u = b * 6.2832, r = mix(9.0, 62.0, sqrt(c));
        at = vec3(cos(u) * r * 1.4, 8.0 + sin(u) * r * 0.62 + sin(time * 0.4 + n) * 0.6, -ahead);
        at.y = max(at.y, ground(at.x, ahead) + 2.0);
        size = mix(0.25, 1.9, d * d * d); id = 300.0 + n; kind = 3.0; rough = 0.9;
        float y = n + time * (0.1 + floor(b * 5.0) * 0.1), x = n * 2.0 + time * (0.1 + floor(c * 4.0) * 0.1);
        v.xz = mat2(cos(y), sin(y), -sin(y), cos(y)) * v.xz;
        v.yz = mat2(cos(x), sin(x), -sin(x), cos(x)) * v.yz;
    }
    vec3 o = normalize(VERTEX), n = v;
    float h = 0.0;
    if (rough > 0.0) {
        vec3 s = o + id * 3.7;
        h = lump(s) - 0.45;
        // Its slope, from two steps to the side.
        vec3 t1 = normalize(cross(o, abs(o.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0))), t2 = cross(o, t1);
        vec3 slope = (t1 * (lump(s + t1 * 0.03) - 0.45 - h) + t2 * (lump(s + t2 * 0.03) - 0.45 - h)) / 0.03 * rough;
        // As the ball is turned, so is its slope.
        vec3 u1 = normalize(cross(v, abs(v.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0)));
        vec3 q = part < 1.5 ? vec3(dot(vec2(slope.x, slope.z), normalize(vec2(dot(v.xz, o.xz), v.x * o.z - v.z * o.x) + 1e-6)), slope.y, dot(vec2(slope.z, -slope.x), normalize(vec2(dot(v.xz, o.xz), v.x * o.z - v.z * o.x) + 1e-6))) : u1 * 0.0;
        n = normalize(v - q);
    }
    world = at + v * size * (1.0 + h * rough);
    normal_ = n;
    body = o * size + id * 5.0;
    trait = vec4(id, kind, size, smoothstep(0.40, 0.66, noise3(o * 2.1 + id)));
    seen = seen_(world);
    // Nobody flies into one.
    POSITION = seen;
}
