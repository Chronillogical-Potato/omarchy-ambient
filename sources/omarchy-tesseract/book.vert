VARYING vec3 world;
VARYING vec3 face;
VARYING vec3 cover;
VARYING vec3 at;
VARYING float lit;
VARYING float side;

float hash(float n) { return fract(sin(n * 12.9898 + 4.1) * 43758.5453); }

// The hypercube turned in 4D, then seen from a point along w: what is nearer
// in the fourth dimension comes out larger, like anything nearer does.
vec3 fold(vec4 p)
{
    p = turn * p;
    return p.xyz * 330.0 / (2.35 - p.w);
}
vec4 axis(int k) { return vec4(k == 0 ? 1.0 : 0.0, k == 1 ? 1.0 : 0.0, k == 2 ? 1.0 : 0.0, k == 3 ? 1.0 : 0.0); }

// Face f of 24: which two axes it spans, and where it sits on the other two.
void sheet(int f, out vec4 u, out vec4 v, out vec4 at)
{
    int pair = f / 4;
    int a = pair < 3 ? 0 : (pair < 5 ? 1 : 2);
    int b = pair == 0 ? 1 : (pair == 1 || pair == 3 ? 2 : 3);
    int c = -1, d = -1;
    for (int k = 0; k < 4; ++k) if (k != a && k != b) { if (c < 0) c = k; else d = k; }
    // Rows are stacked along y wherever the face has one.
    u = axis(a == 1 ? b : a);
    v = axis(a == 1 ? a : b);
    float s = float(f % 2) * 2.0 - 1.0, t = float((f / 2) % 2) * 2.0 - 1.0;
    at = axis(c) * s + axis(d) * t;
}
vec3 trio(float y) { return mix(mix(hueC.rgb, hueA.rgb, smoothstep(0.0, 0.55, y)), hueB.rgb, smoothstep(0.55, 1.0, y)); }

// How loud the music is at t, from its lowest band (0) to its highest (1).
float heard(float t)
{
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i / 4][i % 4], spectrum[j / 4][j % 4], b - float(i));
}

void MAIN()
{
    float i = float(INSTANCE_INDEX);
    float perFace = across * 15.0;
    int f = int(i / perFace);
    float k = i - float(f) * perFace;
    float column = mod(k, across), row = floor(k / across);
    vec4 u, v, o;
    sheet(f, u, v, o);

    // Shelves of unlike books: some lean out, some are missing.
    float r = hash(i), r2 = hash(i + 0.37), r3 = hash(i + 0.71);
    float pitchU = 2.0 / across, pitchV = 2.0 / 15.0;
    float su = -1.0 + (column + 0.5) * pitchU;
    float bottom = -1.0 + (row + 0.10) * pitchV;
    float tall = pitchV * (0.58 + 0.27 * r2);

    // The cell of the mark this book stands in.
    vec2 cell = vec2(floor(column * 15.0 / across), row);
    lit = step(0.5, textureLod(mask, (cell + 5.5) / 25.0, 0.0).r);
    tall = mix(tall, pitchV * 0.86, lit);
    float here = step(0.24, r) + lit;
    if (here < 0.5) {
        world = face = at = cover = vec3(0.0);
        side = 0.0;
        POSITION = vec4(2.0, 2.0, 2.0, 1.0);
        return;
    }

    vec4 p4 = o + u * su + v * (bottom + tall * 0.5);
    vec3 p = fold(p4);
    // The face as it lies in our three dimensions, from its neighbors.
    vec3 du = (fold(p4 + u * 0.01) - p) * 100.0, dv = (fold(p4 + v * 0.01) - p) * 100.0;
    float scale = sqrt(length(du) * length(dv));
    vec3 n = normalize(cross(du, dv) + 1e-5);
    // Spines look at the reader.
    vec3 eye = CAMERA_POSITION - p;
    float toward = dot(n, eye) < 0.0 ? -1.0 : 1.0;
    n *= toward;

    // A wave of books pushed from their shelves, and those near the pointer.
    float d = distance(p, CAMERA_POSITION - eye * 0.0);
    float front = length(p) / 260.0 - wave * 0.75;
    float push = exp(-front * front * 60.0) * smoothstep(0.0, 0.35, wave);
    float reach = dot(p - CAMERA_POSITION, ray);
    float off = length(p - CAMERA_POSITION - ray * reach);
    float touched = touching * exp(-off * off / (900.0 + reach * 6.0)) * step(0.0, reach);
    float breathe = lit * (0.10 + 0.07 * sin(time * 1.7 + cell.x * 0.5 + cell.y * 0.35));
    // Bass in the middle of a shelf, treble at its ends.
    float loud = heard(abs(cell.x - 7.0) / 7.0);
    breathe += lit * loud * 0.20;
    float out_ = (r3 * 0.05 + loud * loud * (0.06 + r3 * 0.34) + breathe + push * (0.25 + r2 * 0.4) + touched * (0.10 + r3 * 0.35)) * scale;
    // Books shrink away before they reach the lens: from where they stand out
    // to, and from further off while a fold stretches them.
    float grown = max(scale - 260.0, 0.0) * 0.45;
    float farEnough = smoothstep(95.0 + grown, 175.0 + grown, min(length(eye), length(eye - n * out_)));
    out_ *= farEnough;

    float deep = 0.105 * scale;
    vec3 q = VERTEX * 0.01;
    float lean = (step(0.86, r2) * (r3 - 0.5) * 0.5) * (1.0 - lit);
    float wide = pitchU * mix(0.62 + 0.30 * r3, 0.93, lit);
    vec3 pos = p + du * (q.x * wide + q.y * tall * lean) + dv * q.y * tall + n * (q.z * deep + out_);
    // Books are not there when they are missing, or about to hit the lens.
    float gone = step(0.5, here) * farEnough;
    pos = mix(p, pos, gone);

    vec3 own = r < 0.35 ? hueA.rgb : (r < 0.5 ? hueB.rgb : (r < 0.65 ? hueC.rgb : (r < 0.78 ? hueF.rgb : (r < 0.9 ? hueE.rgb : hueD.rgb))));
    // By day the covers are pastel cloth, so the mark's own colors stand out.
    vec3 cloth = mix(own * own * (0.10 + 0.34 * r2), mix(own, sky.rgb, 0.50 + 0.22 * r2), light);
    cover = mix(cloth, trio((cell.y + 0.5) / 15.0), lit);
    float run = exp(-fract((cell.x + cell.y) / 30.0 - time * 0.109976066 + float(f) * 0.21) * 7.0);
    float beatWave = 0.4 + 0.6 * cos(length(p) * 0.014 - wave * 2.5);
    lit = lit * (0.72 + run * 1.7) + push * 0.6 * farEnough + touched * 0.55 + lit * kick * 0.5 * beatWave * farEnough + loud * loud * 0.22 * r3;
    at = q + 0.5;
    // Which face of the book this is: 2 the spine, 1 top or bottom, 0 a cover.
    side = abs(NORMAL.z) > 0.5 ? 2.0 : (abs(NORMAL.y) > 0.5 ? 1.0 : 0.0);
    face = normalize(normalize(du) * NORMAL.x + normalize(dv) * NORMAL.y + n * NORMAL.z);
    world = pos;
    POSITION = VIEWPROJECTION_MATRIX * vec4(pos, 1.0);
}
