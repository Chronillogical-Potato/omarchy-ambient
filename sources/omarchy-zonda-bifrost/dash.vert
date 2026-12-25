VARYING vec3 tone;
VARYING vec2 spot;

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
void MAIN()
{
    // Rain and light that the speed draws into lines around the car.
    float i = float(INSTANCE_INDEX), a = hash(i * 1.7) * 6.2831853, r = 3.4 + 9.0 * hash(i * 2.3 + 9.0), len = 0.25 + 2.6 * rise.z * (0.5 + hash(i * 3.1));
    float x = mod(hash(i * 5.9 + 3.0) * 140.0 - passed, 140.0) - 50.0;
    vec2 m = middle(x), v = VERTEX.xy / 100.0;
    vec3 p = vec3(x + v.x * len, 0.25 + abs(sin(a)) * r * 0.75 + m.y, cos(a) * r + m.x + here.w), to = normalize(CAMERA_POSITION - p), up = normalize(cross(vec3(1.0, 0.0, 0.0), to));
    float far = length(CAMERA_POSITION - p);
    VERTEX = p + up * v.y * (0.012 + far * 0.0008);
    spot = v;
    tone = mix(gas(pick(floor(hash(i * 7.7) * 4.0))), vec3(1.0), 0.25) * smoothstep(1.2, 4.0, far) * smoothstep(70.0, 25.0, far) * smoothstep(0.35, 1.1, rise.z) * (0.16 + 0.35 * nitro + 0.2 * treble);
    POSITION = VIEWPROJECTION_MATRIX * vec4(VERTEX, 1.0);
}
