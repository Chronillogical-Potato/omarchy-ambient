VARYING vec3 at;    // from the deck (0) to the blade (1), across it, which one
VARYING vec2 lit_;  // how bright, and how far ahead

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
// The six colors of the theme in a circle, as the bow has them: t goes around it once.
// The scene works them out, as they are the same for every pixel.
vec3 bow(float t)
{
    float x = fract(t) * 6.0, f = fract(x);
    int i = min(int(x), 5);
    f = f * f * (3.0 - 2.0 * f);
    return i < 3 ? mix(bowA[i].rgb, bowA[i + 1].rgb, f) : mix(bowB[i - 3].rgb, bowB[i - 2].rgb, f);
}
// The color of the bridge at a place: it drifts along it and is another one from each side.
float shimmer(float along, float side) { return along * 0.00390625 + 0.045 * side + 0.10 * sin(along * 6.2831853 / 96.0 + time * 0.7) + time * 0.03; }
// The marks stand every 96 m: between them are the blades that carry the bridge.
float stands(float k) { return step(mod(k, 6.0), 0.5); }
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
// The bridge hangs from a pair of blades every 96 m, halfway between two marks. How far
// out from the edge and how high one is, from its foot in the sea (0) to its tip (1).
vec2 blade(float t) { return vec2(1.9 + 5.2 * sin(t * 2.35) * t, -14.0 + 50.0 * t); }
float pylon(int i) { return (floor(here.x / 96.0) + float(i / 2) - 3.0) * 96.0 + 48.0 - here.x; }
// Far ahead they rise out of the haze.
float risen(float x) { return smoothstep(262.0, 190.0, x); }
// The stays, that fan out from each blade to the edge of the deck on both sides of it. A
// line of light that is never thinner than a pixel: it gets dimmer instead.
void MAIN()
{
    int i = INSTANCE_INDEX;
    float side = (i & 1) == 0 ? 1.0 : -1.0, x = pylon(i), t = VERTEX.x, k = VERTEX.z, n = abs(k) - 1.0, out_ = sign(k) * (6.0 + 4.0 * n);
    vec2 m = middle(x), q = middle(x + out_), c = blade(0.50 + 0.056 * n);
    float up = 52.0 * (1.0 - risen(x));
    vec3 a = vec3(x + out_, q.y + 0.93, q.x + side * 7.30), b = vec3(x, m.y + c.y - up, m.x + side * (7.0 + c.x)), p = mix(a, b, t);
    float away = distance(p, CAMERA_POSITION), wide_ = max(0.022, away * 0.0009);
    p += normalize(cross(b - a, CAMERA_POSITION - p)) * VERTEX.y * wide_ * 1.8;
    at = vec3(t, VERTEX.y, k + float(i) * 3.0);
    lit_ = vec2(sqrt(0.022 / wide_) * smoothstep(205.0, 150.0, x) * smoothstep(1.5, 6.0, away), p.x);
    POSITION = VIEWPROJECTION_MATRIX * vec4(p, 1.0);
}
