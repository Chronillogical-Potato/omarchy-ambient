VARYING vec3 world;
VARYING vec3 face;
VARYING vec4 trait;   // seed, part of the mark, height, power
VARYING vec2 within;  // on this face, 0..1

float hash(vec2 p) { return fract(sin(dot(p, vec2(12.9898, 78.233))) * 43758.5453); }
float noise(vec2 p)
{
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(i), hash(i + vec2(1, 0)), f.x), mix(hash(i + vec2(0, 1)), hash(i + vec2(1, 1)), f.x), f.y);
}

// How loud the music is at t, from its lowest band (0) to its highest (1).
float heard(float t)
{
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i / 4][i % 4], spectrum[j / 4][j % 4], b - float(i));
}

void MAIN()
{
    int i = INSTANCE_INDEX;
    // Lots come in groups of three; one group is one cell of the mark.
    vec2 lot = vec2(float(i % 120), float(i / 120)) - vec2(60.0, floor(rows / 6.0) * 3.0);
    vec2 group = floor((lot + 1.5) / 3.0), k = lot - group * 3.0;
    vec2 at = group * 30.0 + k * 8.5;

    vec2 cell = vec2(group.x, -group.y);
    vec2 uv = (cell + 12.5) / 25.0;
    vec3 m = all(greaterThan(uv, vec2(0.0))) && all(lessThan(uv, vec2(1.0))) ? textureLod(mask, uv, 0.0).rgb : vec3(0.0);
    float mark = step(0.5, m.r);
    float seed = hash(lot);

    float district = noise(group * 0.23 + 4.0);
    float h = 7.0 + pow(seed, 3.0) * 34.0 + district * district * 44.0;
    h += step(0.984, hash(lot + 7.0)) * 62.0 * district;
    // A low quarter around and inside the mark lets it stand out.
    h = mix(h, 5.0 + seed * 9.0, smoothstep(0.02, 0.35, m.b));
    vec2 wide = vec2(7.6) * mix(1.0, 0.62 + 0.38 * hash(lot + 3.0), 1.0 - mark);
    h = mix(h, 60.0, mark);
    // Bass in the middle of town, treble toward its edges.
    float loud = heard(length(group) / 19.0);
    h += loud * mix(10.0 + 34.0 * seed, 40.0, mark);

    float t = distance(at, touch.xz);
    h += touching * exp(-t * t * 0.0011) * (16.0 + 8.0 * sin(t * 0.12 - time * 4.0));

    float away = distance(at, outage.xy), age = time - outage.z;
    float front = away - age * 210.0, back = away - (age - 2.2) * 210.0;
    float live = step(age, 9.0);
    h *= 1.0 - 0.45 * live * exp(-front * front * 0.0007) + 0.5 * live * exp(-back * back * 0.0007);
    trait = vec4(seed, mark, h, 1.0 - live * step(front, 0.0) * step(0.0, back) + live * exp(-back * back * 0.003) * 1.4);
    trait.w *= 1.0 + mark * kick * 0.45 + loud * 0.25;

    vec3 v = VERTEX * 0.01;
    face = NORMAL;
    within = abs(NORMAL.y) > 0.5 ? v.xz + 0.5 : vec2(abs(NORMAL.x) > 0.5 ? v.z : v.x, v.y) + 0.5;
    world = vec3(at.x + v.x * wide.x, (v.y + 0.5) * h, at.y + v.z * wide.y);
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
