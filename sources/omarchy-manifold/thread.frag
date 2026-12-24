VARYING vec3 world;
VARYING vec3 aside;
VARYING vec3 body;
VARYING vec4 own;
VARYING float mark_;
VARYING vec4 seen;
uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash(float n) { return float(scramble(uint(int(floor(n + 0.5))) + 0x3c6ef372u) >> 8) / 16777216.0; }
// How loud the music is at t, from its lowest band (0) to its highest (1).
float heard(float t)
{
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i / 4][i % 4], spectrum[j / 4][j % 4], b - float(i));
}
// The theme's colors in a circle, as deep as they go.
vec3 deep_(vec3 c) { float low = min(c.r, min(c.g, c.b)), high = max(c.r, max(c.g, c.b)); return mix(max(c - low * 0.80, 0.0) * high / max(high - low * 0.80, 0.05), c * 0.96, light * 0.35); }
vec3 raw(int n) { return n < 3 ? (n == 0 ? hueR.rgb : n == 1 ? hueY.rgb : hueG.rgb) : n == 3 ? hueC.rgb : n == 4 ? hueB.rgb : n == 5 ? hueM.rgb : hueR.rgb; }
vec3 hue_(float n)
{
    n = mod(n + circle, 6.0);
    int i = int(n);
    return deep_(mix(raw(i), raw(i + 1), smoothstep(0.0, 1.0, n - float(i))));
}
// Whether what is at `at` belongs to this universe. While one takes the place of another,
// the new one is what is seen through a ball that grows: inside it, and behind it.
bool belongs(vec3 at, bool endless)
{
    if (side_ > 1.5) return true;
    vec3 o = CAMERA_POSITION, d = at - o; float far = length(d); d /= far;
    float b = dot(o, d), c = dot(o, o) - ball * ball, h = b * b - c;
    bool through = c < 0.0 || (h > 0.0 && b < 0.0 && (endless || far > -b - sqrt(h)));
    return through == (side_ > 0.5);
}
// What a polished thing sees around it: broad lamps in the colors of the place.
vec3 around(vec3 r, float n)
{
    float a = 0.5 + 0.5 * r.y, stripe = smoothstep(0.55, 0.95, sin(r.x * 5.0 + r.y * 3.0)), lamp = pow(max(dot(r, normalize(vec3(0.4, 0.8, 0.45))), 0.0), 24.0);
    return mix(hue_(n + 3.2) * 0.25, hue_(n + 0.9), a * a) * 0.8 + hue_(n + 4.4) * stripe * 0.7 + vec3(1.5) * lamp;
}
void MAIN()
{
    if (!belongs(world, false)) discard;
    vec3 v = normalize(CAMERA_POSITION - world), s = normalize(aside), up = cross(v, s), n;
    bool joint = body.z > 0.5;
    float r2 = joint ? dot(body.xy, body.xy) : body.x * body.x;
    if (r2 > 1.0) discard;
    s = normalize(s - v * dot(s, v));
    float z = sqrt(1.0 - r2);
    n = joint ? normalize(s * body.x + up * body.y + v * z) : normalize(s * body.x + v * z);
    float id = floor(abs(mark_)), t = fract(mark_), dist = distance(CAMERA_POSITION, world);
    // Its color is the place it has on the sphere, so neighbors agree.
    float place = atan(own.y, own.x) * 0.95493 + own.w * 1.6 + own.z * 0.8, loud = heard(hash(id + 3.0));
    vec3 hue = hue_(place), other = hue_(place + 2.0);
    float rim = 1.0 - z, lamp = pow(max(dot(reflect(-v, n), normalize(vec3(0.4, 0.8, 0.45))), 0.0), 40.0);
    // A light that runs along each.
    float speed = 0.05 * (1.0 + floor(hash(id) * 4.0)), at = fract(t - time * speed / 6.2831853 * 20.0 + hash(id + 9.0)), pulse = joint ? 0.15 : exp(-at * 9.0) * smoothstep(0.0, 0.05, at) * smoothstep(0.0, 0.04, t) * smoothstep(1.0, 0.96, t);
    vec3 c, paper;
    if (style < 0.5) {          // Tubes of light in glass.
        c = hue * (0.22 + 1.25 * pow(z, 2.0)) + other * pow(rim, 2.0) * 1.1 + mix(hue, vec3(1.0), 0.45) * pow(z, 6.0) * (0.10 + 1.6 * pulse + 1.6 * loud);
        paper = mix(hue, ink.rgb, 0.25 + 0.55 * pow(rim, 1.5) - 0.35 * pulse);
    } else if (style < 1.5) {   // Bones of liquid metal.
        c = around(reflect(-v, n), place) * (0.55 + 0.45 * z) + hue * (0.10 + 1.3 * pulse * z * (0.3 + loud));
        paper = mix(around(reflect(-v, n), place), hue, 0.45) * 0.85;
    } else if (style < 2.5) {   // Two strands wound around each other.
        float w = body.x * 1.2 + (joint ? 0.0 : 0.75 * sin(t * 12.566)), strand = smoothstep(-0.12, 0.12, w), seam = smoothstep(0.0, 0.30, abs(w));
        vec3 k = mix(hue, other, joint ? 0.5 : strand); float day = 0.25 + 0.75 * max(dot(n, normalize(vec3(0.3, 0.8, 0.5))), 0.0);
        c = k * (day * 0.95 + 0.8 * pulse + 0.9 * loud) * mix(0.25, 1.0, seam) + vec3(1.0) * lamp * 0.8;
        paper = k * (0.55 + 0.5 * day) * mix(0.45, 1.0, seam);
    } else {                    // Enamel in rings.
        float ring = joint ? 0.0 : smoothstep(-0.2, 0.2, sin(t * 62.83 - time * 2.0)), day = 0.22 + 0.78 * max(dot(n, normalize(vec3(0.3, 0.8, 0.5))), 0.0);
        vec3 k = mix(hue, mix(sky.rgb, other, 0.15), ring * 0.85);
        c = k * (day + 0.5 * loud) + hue * pulse * 0.7 + vec3(1.0) * lamp + hue * rim * 0.25;
        paper = mix(hue, mix(sky.rgb, vec3(1.0), 0.4), ring * 0.85) * (0.50 + 0.55 * day) ;
    }
    c = mix(c, paper + lamp * 0.35, light);
    // With the distance it goes into the sky that is behind it.
    vec2 q = seen.xy / seen.w * 0.5 + 0.5; vec3 far = texture(picture, vec2(q.x, 1.0 - q.y)).rgb;
    c = mix(c, far * far, 1.0 - exp(-pow(dist / 760.0, 2.0)));
    FRAGCOLOR = vec4(c, 1.0);
}
