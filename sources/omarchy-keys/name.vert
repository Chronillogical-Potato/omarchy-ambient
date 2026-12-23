VARYING vec3 world;
VARYING vec3 turned;
VARYING vec3 hue;
VARYING float heat;

float hash(float n) { return fract(sin(n * 12.9898 + 4.1) * 43758.5453); }
mat3 turnY(float a) { float s = sin(a), c = cos(a); return mat3(c, 0, -s, 0, 1, 0, s, 0, c); }
mat3 turnX(float a) { float s = sin(a), c = cos(a); return mat3(1, 0, 0, 0, c, s, 0, -s, c); }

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
    vec2 cell = floor(texelFetch(cells, ivec2(i % 738, 1), 0).rg * 255.0 + 0.5);
    int k = i / 738;
    float seed = hash(float(i));
    // Which letter, and the key it comes from.
    int l = cell.x < 10.0 ? 0 : cell.x < 26.0 ? 1 : cell.x < 37.0 ? 2 : cell.x < 48.0 ? 3 : cell.x < 60.0 ? 4 : cell.x < 71.0 ? 5 : 6;
    float leap = l < 4 ? leapA[l] : leapB[l - 4];
    vec2 from = l == 0 ? homeA.xy : l == 1 ? homeA.zw : l == 2 ? homeB.xy : l == 3 ? homeB.zw : l == 4 ? homeC.xy : l == 5 ? homeC.zw : homeD.xy;

    const float unit = 3.3;
    vec3 q = vec3(float(k % int(side)), float((k / int(side)) % int(side)), float(k / int(side * side)));
    vec3 seat = vec3((cell.x - 40.0) * unit, 84.0 + (9.0 - cell.y) * unit, -62.0);
    seat.xy += (q.xy - (side - 1.0) * 0.5) * unit / side;
    seat.z += (q.z - (deep - 1.0) * 0.5) * 3.2 + sin(cell.x * 0.13 - time * 1.6) * 3.0;
    seat.y += sin(cell.x * 0.09 - time * 1.1) * 2.0;

    // The letters stand on their feet and stretch.
    float loud = heard(cell.x / 80.0);
    seat.y += (18.0 - cell.y) / 18.0 * loud * 24.0;

    float age = time - leap - seed * 0.45;
    float t = clamp(age / 1.05, 0.0, 1.0);
    float ease = 1.0 - pow(1.0 - t, 3.0);
    vec3 start = vec3(from.x + (hash(seed * 91.0) - 0.5) * 11.0, 6.0, from.y + (hash(seed * 57.0) - 0.5) * 11.0);
    vec3 at = mix(start, seat, ease);
    float fly = sin(t * 3.14159265);
    // Up first, then over, in a loose spiral.
    float a = seed * 6.2832 + t * 7.0;
    at += vec3(cos(a), 0.4, sin(a)) * fly * (7.0 + 13.0 * hash(seed * 13.0));
    at.y += fly * 26.0;
    float alive = step(0.0, age) * step(leapB.w, leap);
    // Cleared: it falls apart upward.
    float left = time - leapB.w - seed * 0.5;
    if (leap < leapB.w) {
        float g = clamp(left / 1.7, 0.0, 1.0);
        at = seat + vec3(cos(a) * 30.0, 40.0 + 90.0 * seed, 20.0 + sin(a) * 40.0) * g * g;
        alive = step(leapB.w - 40.0, leap) * (1.0 - g);
        t = 1.0;
        fly = g;
    }
    if (alive <= 0.0) {
        world = turned = hue = vec3(0.0);
        heat = 0.0;
        POSITION = vec4(2.0, 2.0, 2.0, 1.0);
        return;
    }
    float sweep = fract((cell.x + cell.y * 0.5) / 95.0 - time * 0.159950718);
    heat = 0.45 + fly * 1.5 + 0.9 * exp(-sweep * 14.0) + cheer * (0.35 + sin(cell.x * 0.35 - time * 10.0) * 0.35) + exp(-max(age - 1.0, 0.0) * 3.0) * t;
    heat += loud * 0.45 + kick * 0.2;
    at += normalize(seat - vec3(0.0, 84.0, -150.0)) * cheer * cheer * (4.0 + 14.0 * seed);

    float y = cell.y / 18.0;
    hue = mix(mix(hueB.rgb, hueA.rgb, smoothstep(0.0, 0.5, y)), hueC.rgb, smoothstep(0.5, 1.0, y));
    hue = mix(hue, hueD.rgb, fly * 0.5 * seed);
    mat3 spin = turnX(fly * 6.0 * seed) * turnY(fly * 9.0 * (seed - 0.5));
    turned = spin * NORMAL;
    world = at + spin * (VERTEX * 0.01 * vec3(unit / side, unit / side, 3.2) * 0.93) * alive;
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
