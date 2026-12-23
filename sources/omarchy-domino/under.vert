VARYING vec2 spot;
VARYING vec4 tone;
VARYING vec2 place;

float hash(float n) { return fract(sin(n * 12.9898 + 1.7) * 43758.5453); }

// How loud the music is at t, from its lowest band (0) to its highest (1).
float heard(float t)
{
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i / 4][i % 4], spectrum[j / 4][j % 4], b - float(i));
}

// How far over a domino is, in radians, when the falling has come to `front`.
// Counted in dominoes: the one at the front tips on its own until it hits the
// next; those behind it lean on the one ahead, and where their edges touch gives
// their angle from its angle.
const float TALL = 15.0, THICK = 2.2, GAP = 5.0;
float fallen(float order, float after, float last)
{
    float gone = front - order;
    if (gone <= 0.0) return 0.0;
    float touch = asin((GAP - THICK) / TALL), angle;
    int leaning;
    if (gone < after) {
        leaning = int(floor(gone));
        angle = touch * pow(gone - floor(gone), 1.5);
    } else {
        // Nobody left to hit: down it goes.
        leaning = int(floor(after + 0.5));
        float more = gone - after;
        angle = min(touch * (pow(min(more, 1.0), 1.5) + max(more - 1.0, 0.0) * (1.5 + 0.55 * more)), last);
    }
    for (int i = 0; i < min(leaning, 18); ++i) angle += asin(clamp((GAP * cos(angle) - THICK) / TALL, -0.146, 1.0));
    return min(angle, 1.5);
}

void MAIN()
{
    // What a domino does to the table: a shadow that reaches as far as it leans,
    // or, for `lamp`, the light it gives once it is down.
    vec4 at = texelFetch(run, ivec2(INSTANCE_INDEX, 0), 0), more = texelFetch(run, ivec2(INSTANCE_INDEX, 1), 0);
    float angle = fallen(at.w, more.x, more.y), reach = TALL * sin(angle), high = TALL * cos(angle);
    vec2 q = VERTEX.xy * 0.02, fore = vec2(cos(at.z), sin(at.z));
    spot = q;
    vec2 p;
    if (lamp > 0.5) p = vec2(reach * 0.5 + q.x * 17.0, q.y * 15.0);
    else p = vec2(mix(-2.6, reach + 2.8, q.x * 0.5 + 0.5), q.y * 6.0);
    vec2 on = at.xy + vec2(fore.x * p.x - fore.y * p.y, fore.y * p.x + fore.x * p.y);
    // The lamp is up on the left: standing ones throw a longer shade.
    if (lamp < 0.5) on += vec2(0.30, -0.22) * high * smoothstep(-0.2, 1.0, q.x * fore.x - q.y * fore.y);
    place = at.xy;
    tone = vec4(smoothstep(0.25, 1.0, angle), exp(-max(front - at.w, 0.0) * 0.22) * step(at.w, front), heard(fract(float(INSTANCE_INDEX) * 0.618)), high / TALL);
    POSITION = VIEWPROJECTION_MATRIX * vec4(on.x, 0.05, on.y, 1.0);
}
