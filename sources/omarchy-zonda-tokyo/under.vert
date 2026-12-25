VARYING vec2 spot;
VARYING vec4 which;
VARYING float far;

// Whole numbers all the way: with sines two neighbours may not agree on a corner.
uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash(float n) { return float(scramble(uint(int(floor(n * 256.0 + 0.5))) + 0x9e3779b9u) >> 8) / 16777216.0; }
// The track. The car stands still at the origin and the road runs under it: `here`
// is how far along the lap it is, the bend of the road at that place, its slope and
// the car's own lane; `rise` the same for the climb, then the speed and the brakes.
const float LAP = 6144.0, GATE = 16.0;
float swing(float s) { float w = s * 6.2831853 / LAP; return 60.0 * sin(7.0 * w) + 14.0 * sin(17.0 * w + 1.3) + 3.0 * sin(31.0 * w + 4.1); }
float climb(float s) { float w = s * 6.2831853 / LAP; return 10.0 * sin(5.0 * w + 0.7) + 2.0 * sin(13.0 * w + 2.0); }
// Where the middle of the road lies x meters ahead of the car: aside, and up.
vec2 middle(float x) { return vec2(swing(here.x + x) - here.y - here.z * x - here.w, climb(here.x + x) - rise.x - rise.y * x); }

vec3 pick(float i) { int k = int(mod(i, 4.0)); return k == 0 ? hueA.rgb : k == 1 ? hueB.rgb : k == 2 ? hueC.rgb : mix(hueF.rgb, hueD.rgb, 0.25); }
// The gas in a tube: the theme's color without its grey.
// A theme without colors gets a softer white, or it would only glare.
vec3 gas(vec3 c)
{
    float most = max(max(c.r, max(c.g, c.b)), 0.05), hue = 1.0 - min(c.r, min(c.g, c.b)) / most;
    c /= most;
    return mix(pow(c, vec3(1.7)), c, 0.25) * mix(mix(0.78, 0.55, light), 1.0, smoothstep(0.04, 0.18, hue));
}
// A torii stands every 192 m; nothing turns over this road.
float stands(float k) { return step(abs(mod(k, 12.0) - 6.0), 0.5); }
vec3 tint(float k) { float b = mod(k, LAP / GATE) / 12.0; return gas(mix(pick(floor(b)), pick(floor(b) + 1.0), smoothstep(0.90, 1.0, fract(b)))); }
// The marks the road goes through turn about a hub above it, each a little ahead of
// the one before: a tunnel of them is a spiral. They swing around as the car passes.
// At any turn their strokes stay outside the walls: the road is never crossed.
const float HUB = 3.2, SIZE = 28.0 / 15.0;
vec2 wheel(float k, float x) { float a = turn + k * 0.16362462 - 1.1 * x / (abs(x) + 18.0); return vec2(cos(a), sin(a)); }
// The marks to pick up while someone plays, a place every 12 m: rows of six with a gap
// after them, some straight and some across the road. 99 where there is none.
const float COIN = 12.0;
float coin(float k)
{
    k = mod(k, LAP / COIN);
    float row = floor(k / 8.0), j = k - row * 8.0, from = floor(hash(row + 131.0) * 5.0) - 2.0, to = hash(row + 197.0) < 0.45 ? from : floor(hash(row + 251.0) * 5.0) - 2.0;
    return j > 5.5 || hash(row + 71.0) < 0.15 ? 99.0 : 1.9 * mix(from, to, smoothstep(0.0, 1.0, j / 5.0));
}
// Puts a piece whose own middle lies x meters ahead: `aside` meters off the middle of the
// road, turned with it. p is along it, up, and away from the road's middle.
vec2 heading(float x) { return normalize(vec2(1.0, middle(x + 1.0).x - middle(x - 1.0).x) * vec2(2.0, 1.0)); }
vec3 put(float x, vec3 p, vec2 t) { vec2 m = middle(x); return vec3(x + p.x * t.x - p.z * t.y, p.y + m.y, m.x + p.x * t.y + p.z * t.x); }
// Far ahead the town comes up out of the haze.
float risen(float x) { return smoothstep(285.0, 200.0, x); }
// What a rival leaves on the road: its shadow and the light under it.
void MAIN()
{
    int i = INSTANCE_INDEX;
    vec4 a = i < 4 ? castA[i] : castA2[i - 4], b = i < 4 ? castB[i] : castB2[i - 4];
    vec3 v = VERTEX * vec3(5.6, 0.0, 2.6) + vec3(-1.0, 0.0, 0.0);
    float c = cos(a.z), s = sin(a.z);
    vec2 t = heading(a.x);
    vec3 p = put(a.x, vec3(v.x * c - v.z * s, 0.0, a.y + v.x * s + v.z * c), t);
    p.y = middle(p.x).y + 0.03;
    if (b.w * game < 0.02 || abs(a.x) > 260.0) p.y = -500.0;
    spot = v.xz;
    which = vec4(a.w, b.x, b.y, b.w);
    far = distance(p, CAMERA_POSITION);
    POSITION = VIEWPROJECTION_MATRIX * vec4(p, 1.0);
}
