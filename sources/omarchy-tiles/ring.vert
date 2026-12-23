VARYING vec3 hue;
VARYING vec3 face;

const float TAU = 6.2831853;
float hash(float n) { return fract(sin(n * 12.9898 + 4.1) * 43758.5453); }

// How loud the music is at t, from its lowest band (0) to its highest (1).
float heard(float t)
{
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i / 4][i % 4], spectrum[j / 4][j % 4], b - float(i));
}

void MAIN()
{
    // Three belts, each leaning its own way, passing in front and behind.
    float i = float(INSTANCE_INDEX);
    float belt = mod(i, 3.0);
    float a = hash(i) * TAU + time * (0.16 - belt * 0.045) * (belt == 1.0 ? -1.0 : 1.0);
    float r = 300.0 + belt * 62.0 + (hash(i + 0.4) - 0.5) * 34.0;
    r *= 1.0 + pulse * 0.10 * sin(a * 3.0 + time * 5.0);
    vec3 p = vec3(cos(a) * r, (hash(i + 0.8) - 0.5) * 12.0, sin(a) * r);
    float t = 0.30 + belt * 0.38, s = sin(t), c = cos(t);
    p = belt == 1.0 ? vec3(p.x * c - p.y * s, p.x * s + p.y * c, p.z) : vec3(p.x, p.y * c - p.z * s, p.y * s + p.z * c);
    p.z -= 150.0;
    float loud = heard(hash(i + 0.55));
    float size = (1.4 + pow(hash(i + 0.2), 5.0) * 9.0) * (1.0 + loud * 1.1);
    // Nothing passes between the viewer and the windows.
    size *= max(smoothstep(-40.0, -110.0, p.z), smoothstep(1.0, 1.25, max(abs(p.x) / 235.0, abs(p.y - 10.0) / 150.0)));
    float w = time * floor((0.5 + hash(i + 0.6)) * 1000.0 + 0.5) * 0.001 + i, sw = sin(w), cw = cos(w);
    vec3 v = VERTEX * 0.01 * size, n = NORMAL;
    v = vec3(v.x * cw - v.z * sw, v.y, v.x * sw + v.z * cw);
    v = vec3(v.x, v.y * cw - v.z * sw, v.y * sw + v.z * cw);
    n = vec3(n.x * cw - n.z * sw, n.y, n.x * sw + n.z * cw);
    n = vec3(n.x, n.y * cw - n.z * sw, n.y * sw + n.z * cw);
    float k = hash(i + 0.9) * 5.0;
    hue = k < 1.0 ? hueA.rgb : (k < 2.0 ? hueB.rgb : (k < 3.0 ? hueC.rgb : (k < 4.0 ? hueD.rgb : hueE.rgb)));
    hue *= 0.8 + step(0.88, hash(i + 0.35)) * 1.6 + loud * 0.9;
    face = n;
    POSITION = VIEWPROJECTION_MATRIX * vec4(p + v, 1.0);
}
