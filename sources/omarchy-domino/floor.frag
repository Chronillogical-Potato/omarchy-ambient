VARYING vec3 world;

// How loud the music is at t, from its lowest band (0) to its highest (1).
float heard(float t)
{
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i / 4][i % 4], spectrum[j / 4][j % 4], b - float(i));
}

// The dark (or bright) room around the table.
vec3 room(vec3 d)
{
    float up = clamp(d.y * 1.4 + 0.25, 0.0, 1.0);
    vec3 dark = mix(sky.rgb * 0.55 + hueA.rgb * 0.045, sky.rgb * 0.9 + hueB.rgb * 0.05, up);
    vec3 pale = mix(mix(sky.rgb, hueA.rgb, 0.10), sky.rgb, up);
    return mix(dark, pale, light);
}
// What a polished face mirrors: two long lamps over the table.
vec3 lamps(vec3 r)
{
    vec2 q = r.xz / max(r.y, 0.05);
    float a = smoothstep(0.42, 0.20, abs(q.x + 0.55)) * smoothstep(1.7, 1.0, abs(q.y)), b = smoothstep(0.30, 0.12, abs(q.x - 0.95)) * smoothstep(1.4, 0.8, abs(q.y + 0.2));
    return (mix(hueC.rgb, vec3(1.0), 0.65) * a + mix(hueB.rgb, vec3(1.0), 0.55) * b * 0.8) * step(0.0, r.y);
}
// The color of a place on the mark.
vec3 paint(vec2 p)
{
    float t = clamp((p.x + p.y) / 280.0 + 0.5, 0.0, 1.0);
    vec3 c = mix(hueA.rgb, hueB.rgb, smoothstep(0.10, 0.62, t));
    return mix(c, hueC.rgb, smoothstep(0.62, 1.0, t));
}

void MAIN()
{
    vec3 v = world - CAMERA_POSITION;
    float far = length(v);
    vec3 d = v / far, r = vec3(d.x, -d.y, d.z);
    vec3 own = mix(mix(sky.rgb * 0.55, hueA.rgb, 0.05), mix(sky.rgb, ink.rgb, 0.11), light);
    float pool = exp(-dot(world.xz, world.xz) * 0.000028);
    vec3 col = own * mix(0.65 + 1.3 * pool, 0.80 + 0.10 * pool, light);
    // Rings run out over the lacquer with the bass.
    float ring = length(world.xz) * 0.0045;
    col += hueA.rgb * heard(ring) * exp(-ring * 2.4) * mix(0.10, 0.03, light);
    float edge = pow(1.0 - max(r.y, 0.0), 4.0);
    col += lamps(r) * mix(0.30, 0.25, light) * edge;
    float haze = 1.0 - exp(-far * far * 0.0000022);
    // Polished: what stands on it shows through, more so at a low angle.
    float cover = mix(mix(0.80, 0.90, light), 0.52, edge);
    float gone = max(haze, smoothstep(280.0, 700.0, length(world.xz)));
    cover = max(cover, gone);
    // The picture under it is added to this: on paper it must make room, or all comes out white.
    FRAGCOLOR = vec4(mix(col, room(d), gone) * mix(1.0, cover, light), cover);
}
