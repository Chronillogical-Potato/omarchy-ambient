VARYING vec3 world;
VARYING vec3 turned;
VARYING vec3 own;
VARYING vec4 tone;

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
    vec4 at = texelFetch(run, ivec2(INSTANCE_INDEX, 0), 0), more = texelFetch(run, ivec2(INSTANCE_INDEX, 1), 0);
    float id = float(INSTANCE_INDEX), angle = fallen(at.w, more.x, more.y), up = 1.0 - smoothstep(0.0, 0.2, angle);
    own = VERTEX;
    // The hand brushes past those that stand, and a beat makes them hop.
    vec2 to = at.xy - touch.xz, fore = vec2(cos(at.z), sin(at.z));
    float brush = exp(-dot(to, to) * 0.0022) * touching * up, hop = up * heard(fract(id * 0.618)) * (0.5 + 0.8 * kick) * 1.8;
    angle += brush * 0.10 * sin(time * 9.0 + id) * 0.6;
    // It turns over its front lower edge.
    vec3 p = VERTEX + vec3(-THICK * 0.5, TALL * 0.5, 0.0), n = NORMAL;
    float c = cos(angle), s = sin(angle);
    p = vec3(p.x * c + p.y * s + THICK * 0.5, -p.x * s + p.y * c + hop, p.z);
    n = vec3(n.x * c + n.y * s, -n.x * s + n.y * c, n.z);
    world = vec3(at.x + fore.x * p.x - fore.y * p.z, p.y, at.y + fore.y * p.x + fore.x * p.z);
    turned = vec3(fore.x * n.x - fore.y * n.z, n.y, fore.y * n.x + fore.x * n.z);
    // Fallen, lit as the front passes, its own number, and the brush of the hand.
    tone = vec4(smoothstep(0.25, 1.0, angle), exp(-max(front - at.w, 0.0) * 0.22) * step(at.w, front), id, brush);
    if (mirrored > 0.5) { world.y = -world.y; turned.y = -turned.y; }
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
