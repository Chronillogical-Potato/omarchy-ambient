VARYING vec3 own;
VARYING vec3 face;
VARYING vec3 world;
VARYING float loud;

// Shared by all of the scene: the wind, and the mirror. With flip the same
// models are drawn upside down, as the water shows them.
vec3 sway(vec3 p, float flex)
{
    float g = 0.45 + wind * 1.5;
    float slow = sin(time * 0.8 + p.x * 0.05) + 0.5 * sin(time * 1.7 + p.z * 0.11);
    p.x += (slow * 0.55 + wind * 1.4) * flex * flex * 2.4 * g + sin(time * 3.1 + p.y + p.x) * 0.10 * flex * g;
    p.y += sin(time * 1.3 + p.x * 0.12) * 0.40 * flex * flex * g;
    return p;
}
vec3 mirrored(vec3 p)
{
    if (flip < 0.5) return p;
    p.x += sin(p.y * 1.6 + time * 1.5) * (0.12 + 0.016 * p.y) + sin(p.y * 0.55 - time * 0.9 + p.z) * 0.25;
    return vec3(p.x, -p.y, p.z);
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
    own = VERTEX * 0.02;
    face = NORMAL;
    loud = heard(fract(hook.x * 0.37 + hook.z * 0.11));
    // Round in the middle, hanging from its hook and swinging.
    vec3 p = own * vec3(1.45, 1.75, 1.45) * vec3(1.0 - 0.0, 1.0, 1.0 - 0.0);
    p.y -= 4.4;
    if (cord > 0.5) p = vec3(own.x * 0.05, own.y * 1.5 - 1.3, own.z * 0.05);
    float a = sin(time * 0.9 + hook.x) * (0.06 + 0.16 * wind + 0.12 * bass);
    p = vec3(p.x * cos(a) - p.y * sin(a), p.x * sin(a) + p.y * cos(a), p.z);
    world = sway(hook, 0.8) + p;
    POSITION = VIEWPROJECTION_MATRIX * vec4(mirrored(world), 1.0);
}
