VARYING vec3 world;
VARYING vec3 turned;
VARYING vec2 spot;       // on the cap, from its center
VARYING vec4 trait;      // width, legend, tone, down
VARYING vec3 glow;
VARYING float inward;

// Light spreading over the board from the last presses.
float ripple(vec4 p, vec2 at)
{
    float age = time - p.z;
    if (age < 0.0 || age > 4.0) return 0.0;
    float d = distance(at, p.xy) - age * 92.0;
    return p.w * exp(-d * d * 0.006) * exp(-age * 1.1);
}
float ripples(vec2 at)
{
    return ripple(press0, at) + ripple(press1, at) + ripple(press2, at) + ripple(press3, at) + ripple(press4, at) + ripple(press5, at);
}
vec3 rainbow(vec2 at)
{
    float t = fract(at.x / 300.0 + at.y / 400.0 - time * 0.049974652) * 4.0;
    vec3 c = mix(hueA.rgb, hueC.rgb, smoothstep(0.0, 1.0, t));
    c = mix(c, hueB.rgb, smoothstep(1.0, 2.0, t));
    c = mix(c, hueD.rgb, smoothstep(2.0, 3.0, t));
    return mix(c, hueA.rgb, smoothstep(3.0, 4.0, t));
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
    vec4 data = INSTANCE_DATA;
    vec2 at = INSTANCE_MODEL_MATRIX[3].xz;
    float down = 0.0;
    if (abs(held.x - data.y) < 0.5 || abs(held.y - data.y) < 0.5 || abs(held.z - data.y) < 0.5) down = 1.0;
    // Coming up again: the newest press of this key.
    for (int i = 0; i < 6; ++i) {
        vec4 p = i == 0 ? press0 : i == 1 ? press1 : i == 2 ? press2 : i == 3 ? press3 : i == 4 ? press4 : press5;
        if (distance(p.xy, at) < 1.0) down = max(down, exp(-max(0.0, time - p.z - 0.25) * 9.0) * step(time - p.z, 3.0));
    }
    float wave = ripples(at);
    float t = distance(at, touch.xz);
    float near = touching * exp(-t * t * 0.0016);
    vec3 v = VERTEX;
    v.x += UV0.x * (data.x - 1.0) * 9.5;
    spot = v.xz;
    inward = UV0.y;
    v.y += -5.0 * down + wave * 4.2 + near * 3.5 + sin(at.x * 0.03 + at.y * 0.05 - time * 1.1) * 0.8;
    // Columns of keys light up from the space bar to the top row.
    float loud = heard((at.x + 145.0) / 290.0), row = (45.0 - at.y) / 90.0;
    float lit = smoothstep(row - 0.05, row + 0.12, loud * 1.7);
    v.y += lit * 3.6;
    glow = rainbow(at) * (wave * 1.6 + near * 0.9 + down * 1.8 + cheer * 0.35 * (0.5 + 0.5 * sin(at.x * 0.035 - time * 6.0)) + lit * 1.35);
    trait = vec4(data.xyz, down);
    world = v + vec3(at.x, 0.0, at.y);
    turned = NORMAL;
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
