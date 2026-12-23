VARYING vec3 world;
VARYING vec3 face;
VARYING vec3 hue;
VARYING float lit;
VARYING float ahead;
VARYING float edge;
VARYING vec2 tile;

const float TAU = 6.2831853;

// The tunnel's course, in whole waves per lap so the wrap is seamless, seen
// from a camera that always looks down its own stretch of it.
vec2 course(float s)
{
    float a = s / lap * TAU;
    return vec2(sin(a * 5.0) * 210.0 + sin(a * 11.0 + 1.0) * 62.0, cos(a * 4.0) * 150.0 + sin(a * 9.0) * 58.0);
}
vec2 bend(float ahead)
{
    vec2 slope = (course(way + 1.0) - course(way - 1.0)) * 0.5;
    return course(way + ahead) - course(way) - slope * ahead;
}
float hash(float n) { return fract(sin(n * 12.9898 + 4.1) * 43758.5453); }
vec3 ramp(float t)
{
    t = fract(t) * 5.0;
    vec3 c = mix(hueA.rgb, hueC.rgb, clamp(t, 0.0, 1.0));
    c = mix(c, hueE.rgb, clamp(t - 1.0, 0.0, 1.0));
    c = mix(c, hueD.rgb, clamp(t - 2.0, 0.0, 1.0));
    c = mix(c, hueB.rgb, clamp(t - 3.0, 0.0, 1.0));
    return mix(c, hueA.rgb, clamp(t - 4.0, 0.0, 1.0));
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
    float i = float(INSTANCE_INDEX);
    float slot = mod(i, 84.0), ring = floor(i / 84.0);
    float side = floor(slot / 21.0), lane = mod(slot, 21.0);
    float first = floor(way / pitch) - 3.0;
    float id = mod(first + ring + lap / pitch, lap / pitch);
    ahead = (first + ring) * pitch - way;

    // Side walls carry the name, floor and ceiling the mark.
    lit = 0.0;
    if (side < 1.5) {
        float column = mod(id, 96.0);
        // On the right wall reading runs toward the camera.
        if (side < 0.5) column = 95.0 - column;
        column -= 7.0;
        if (column >= 0.0 && column < 81.0 && lane >= 1.0 && lane <= 19.0)
            lit = step(0.5, textureLod(word, vec2((column + 5.5) / 91.0, (lane - 1.0 + 5.5) / 29.0), 0.0).r);
    } else {
        float column = mod(id, 24.0) - 4.0;
        if (column >= 0.0 && column < 15.0 && lane >= 3.0 && lane <= 17.0)
            lit = step(0.5, textureLod(icon, vec2((lane - 3.0 + 5.5) / 25.0, (column + 5.5) / 25.0), 0.0).r);
    }

    float key = id * 21.0 + lane + side * 7919.0;
    float r = hash(key);
    float wave = 0.5 + 0.5 * sin(id * 0.35 - time * 3.0 + side * 1.6);
    float tall = 3.0 + r * r * 15.0 * (1.0 - lit) + lit * (9.0 + wave * 9.0);
    hue = ramp(id / 96.0 * 1.0 + side * 0.06 + time * 0.020053523);
    // The shot is a ring of light racing ahead of the camera, eased in as it leaves.
    float near = ahead - shot;
    float hot = exp(-near * near * 0.00012) * smoothstep(0.0, 260.0, shot) * smoothstep(0.0, 140.0, ahead);
    tall += hot * 14.0;
    // The bass along the middle of each wall, the treble in the corners.
    float loud = heard(abs(lane - 10.0) / 10.0) * (0.75 + 0.25 * sin(id * 0.9 - time * 5.0));
    tall += loud * (8.0 + 24.0 * r) * mix(1.0, 0.6, lit);
    float ringWave = 0.45 + 0.55 * exp(-(ahead - shot * 0.65) * (ahead - shot * 0.65) * 0.00001225);
    edge = lit * (0.85 + wave * 0.45) + hot * 0.55 + step(0.985, r) * 0.9 * (0.5 + 0.5 * sin(time * 6.0 + key)) + flash * 0.08
         + loud * loud * (0.35 + 0.5 * r) * (1.0 - lit) + lit * kick * 0.25 * ringWave;
    edge = min(edge, 1.6);

    const float HALF = 105.0;
    vec3 v = vec3((lane - 10.0) * 10.0 + VERTEX.x * 0.092, -HALF + (VERTEX.y * 0.01 + 0.5) * tall, VERTEX.z * 0.01 * pitch * 0.92);
    vec3 n = NORMAL;
    tile = UV0;

    // Blown open: panels tumble out, the lit ones last.
    float go = clamp(open * 1.7 - r * 0.7, 0.0, 1.0);
    go *= go;
    float s = sin(go * (r * 9.0 - 4.5)), c = cos(go * (r * 9.0 - 4.5));
    vec3 pivot = vec3((lane - 10.0) * 10.0, -HALF, 0.0);
    v -= pivot;
    v = vec3(v.x, v.y * c - v.z * s, v.y * s + v.z * c);
    n = vec3(n.x, n.y * c - n.z * s, n.y * s + n.z * c);
    v += pivot + vec3(pivot.x * go * 1.6, -go * (90.0 + 420.0 * hash(key + 0.5)) * mix(1.0, 0.55, lit), 0.0);

    // From the floor to its own wall.
    if (side < 0.5) { v.xy = vec2(-v.y, v.x); n.xy = vec2(-n.y, n.x); }
    else if (side < 1.5) { v.xy = vec2(v.y, v.x); n.xy = vec2(n.y, n.x); }
    else if (side < 2.5) { }
    else { v.y = -v.y; n.y = -n.y; }

    v.z -= ahead;
    v.xy += bend(ahead);
    world = v;
    face = n;
    POSITION = VIEWPROJECTION_MATRIX * vec4(v, 1.0);
}
