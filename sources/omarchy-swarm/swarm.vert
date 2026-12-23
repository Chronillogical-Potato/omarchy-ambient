VARYING vec3 world;
VARYING vec3 turned;
VARYING vec3 hue;
VARYING float heat;

const float TAU = 6.2831853;
float hash(float n) { return fract(sin(n * 12.9898 + 4.1) * 43758.5453); }

mat3 turnY(float a) { float s = sin(a), c = cos(a); return mat3(c, 0, -s, 0, 1, 0, s, 0, c); }
mat3 turnX(float a) { float s = sin(a), c = cos(a); return mat3(1, 0, 0, 0, c, s, 0, -s, c); }
mat3 turnZ(float a) { float s = sin(a), c = cos(a); return mat3(c, s, 0, -s, c, 0, 0, 0, 1); }

vec3 ramp(float t)
{
    t = fract(t) * 5.0;
    vec3 c = mix(hueA.rgb, hueC.rgb, clamp(t, 0.0, 1.0));
    c = mix(c, hueE.rgb, clamp(t - 1.0, 0.0, 1.0));
    c = mix(c, hueD.rgb, clamp(t - 2.0, 0.0, 1.0));
    c = mix(c, hueB.rgb, clamp(t - 3.0, 0.0, 1.0));
    return mix(c, hueA.rgb, clamp(t - 4.0, 0.0, 1.0));
}
vec3 trio(float y) { return mix(mix(hueC.rgb, hueA.rgb, smoothstep(0.0, 0.55, y)), hueB.rgb, smoothstep(0.55, 1.0, y)); }

struct Seat { vec3 at; vec3 size; vec3 hue; float heat; mat3 spin; };

// How loud the music is at t, from its lowest band (0) to its highest (1).
float heard(float t)
{
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i / 4][i % 4], spectrum[j / 4][j % 4], b - float(i));
}

// Cubes left over once a shape is full orbit it as dust.
Seat dust(float i, float inner, float spread)
{
    Seat s;
    float a = hash(i) * TAU + time * floor(50.0 + hash(i + 0.3) * 130.0) * 0.001;
    float r = inner + pow(hash(i + 0.7), 1.6) * spread;
    float y = (hash(i + 0.9) - 0.5) * (40.0 + r * 0.35);
    s.at = turnX(0.35) * vec3(cos(a) * r, y, sin(a) * r);
    s.size = vec3(0.5 + hash(i + 0.5) * 1.3);
    s.hue = ramp(hash(i + 0.2));
    s.heat = 0.35 + 0.65 * step(0.9, hash(i + 0.6));
    s.spin = turnY(time * 0.7 + i) * turnX(time * 0.5 + i * 0.3);
    return s;
}

Seat seat(int shape, float i)
{
    Seat s;
    s.spin = mat3(1.0);
    float n = i / count;

    if (shape == 0) {
        // The mark: every cell a stack of cubes.
        float side = count > 10000.0 ? 5.0 : (count > 7000.0 ? 4.0 : 3.0);
        float deep = count > 10000.0 ? 4.0 : 3.0;
        float per = side * side * deep;
        float c = floor(i / per);
        if (c >= 95.0) return dust(i, 150.0, 260.0);
        vec2 cell = floor(texelFetch(cells, ivec2(int(c), 0), 0).rg * 255.0 + 0.5);
        float k = i - c * per;
        vec3 q = vec3(mod(k, side), mod(floor(k / side), side), floor(k / (side * side)));
        const float unit = 13.5;
        s.at = vec3((cell.x - 7.0) * unit, (7.0 - cell.y) * unit, 0.0);
        s.at.xy += (q.xy - (side - 1.0) * 0.5) * unit / side;
        s.at.z = (q.z - (deep - 1.0) * 0.5) * unit / side * 1.6;
        float wave = sin(cell.x * 0.55 + cell.y * 0.4 - time * 2.2);
        s.at.z += wave * 4.5 + heard(abs(cell.x - 7.0) / 7.0) * (1.0 + q.z) * 13.0;
        s.size = vec3(unit / side * 0.9, unit / side * 0.9, unit / side * 1.45);
        s.hue = trio(1.0 - cell.y / 14.0);
        s.heat = 0.55 + 0.75 * smoothstep(0.75, 1.0, wave);
        return s;
    }
    if (shape == 1) {
        // The name, on a flag in the wind.
        float per = floor(count / 738.0);
        float side = per >= 16.0 ? 2.0 : (per >= 8.0 ? 2.0 : 1.0);
        float deep = max(1.0, floor(per / (side * side)));
        per = side * side * deep;
        float c = floor(i / per);
        if (c >= 738.0) return dust(i, 170.0, 260.0);
        vec2 cell = floor(texelFetch(cells, ivec2(int(c), 1), 0).rg * 255.0 + 0.5);
        float k = i - c * per;
        vec3 q = vec3(mod(k, side), mod(floor(k / side), side), floor(k / (side * side)));
        const float unit = 5.9;
        s.at = vec3((cell.x - 40.0) * unit, (9.0 - cell.y) * unit * 1.25, 0.0);
        s.at.xy += (q.xy - (side - 1.0) * 0.5) * vec2(unit, unit * 1.25) / side;
        s.at.z = (q.z - (deep - 1.0) * 0.5) * 3.4;
        float w = s.at.x * 0.018 - time * 1.4;
        s.at.z += sin(w) * 16.0 + s.at.x * s.at.x * 0.0007;
        s.at.y += sin(w * 0.7 + 1.0) * 5.0;
        // Letters stretch upward from their feet with the band they stand on.
        s.at.y += (18.0 - cell.y) / 18.0 * heard(cell.x / 80.0) * 46.0;
        s.spin = turnY(-cos(w) * 0.28);
        s.size = vec3(unit / side, unit * 1.25 / side, 3.4) * 0.92;
        float sweep = fract(cell.x / 81.0 * 0.8 + cell.y * 0.012 - time * 0.130029589);
        s.hue = ramp(cell.x / 81.0 * 0.8 + time * 0.029921130);
        s.heat = 0.6 + 1.1 * exp(-sweep * 16.0);
        return s;
    }
    if (shape == 2) {
        // A planet of rising towers, and its ring.
        if (n < 0.72) {
            float m = i / (count * 0.72);
            float y = 1.0 - 2.0 * m, r = sqrt(max(0.0, 1.0 - y * y)), a = i * 2.39996323;
            vec3 d = vec3(cos(a) * r, y, sin(a) * r);
            float land = sin(d.x * 5.0 + 1.0) * sin(d.y * 6.0) * sin(d.z * 5.0 + 2.0) + sin(d.x * 11.0 + d.z * 7.0) * 0.25;
            float high = max(land, 0.0);
            float pulse = 0.5 + 0.5 * sin(time * 2.0 - d.y * 7.0 + d.x * 3.0);
            mat3 globe = turnZ(0.4) * turnY(time * 0.28);
            vec3 u = normalize(cross(abs(d.y) > 0.98 ? vec3(1, 0, 0) : vec3(0, 1, 0), d));
            float tall = 2.0 + high * (22.0 + 14.0 * pulse) + heard(abs(d.y)) * 16.0;
            s.at = globe * (d * (80.0 + tall * 0.5));
            s.spin = globe * mat3(u, d, cross(u, d));
            s.size = vec3(2.9, tall, 2.9);
            s.hue = mix(mix(hueA.rgb, hueC.rgb, 0.5 + 0.5 * d.y) * 0.55, mix(hueE.rgb, hueD.rgb, pulse), smoothstep(0.02, 0.35, high));
            s.heat = 0.35 + high * pulse * 1.4;
            return s;
        }
        float a = hash(i) * TAU + time * floor(550.0 - hash(i + 0.4) * 200.0) * 0.001;
        float r = 128.0 + hash(i + 0.4) * 78.0;
        r += step(0.5, fract(r * 0.045)) * 4.0;
        s.at = turnZ(0.4) * turnX(0.16) * vec3(cos(a) * r, (hash(i + 0.8) - 0.5) * 3.0, sin(a) * r);
        s.size = vec3(1.1 + hash(i + 0.2) * 1.8);
        s.hue = mix(hueB.rgb, hueD.rgb, hash(i + 0.1));
        s.heat = 0.5 + step(0.94, hash(i + 0.5));
        s.spin = turnY(time + i);
        return s;
    }
    if (shape == 3) {
        // A spiral galaxy.
        float arm = floor(hash(i) * 3.0);
        float r = pow(hash(i + 0.13), 0.72) * 235.0 + 3.0;
        float scatter = (hash(i + 0.31) - 0.5) * (hash(i + 0.77)) * 1.5;
        float a = arm * TAU / 3.0 + log(r) * 2.3 + scatter - time * floor(14000.0 / (r * 0.3 + 24.0)) * 0.001;
        float thick = exp(-r * 0.03) * 34.0 + 5.0;
        vec3 p = vec3(cos(a) * r, (hash(i + 0.53) + hash(i + 0.59) - 1.0) * thick, sin(a) * r);
        s.at = turnX(0.62) * turnZ(0.22) * p;
        s.size = vec3(1.0 + hash(i + 0.9) * 2.0);
        s.hue = mix(hueD.rgb, trio(hash(i + 0.21)), smoothstep(12.0, 90.0, r));
        s.heat = 0.45 + exp(-r * 0.024) * 1.6 + step(0.97, hash(i + 0.6)) * 1.5;
        s.spin = turnY(time * 0.8 + i) * turnX(i);
        return s;
    }
    if (shape == 4) {
        // A (2,3) torus knot, plated.
        const float WIDTH = 14.0;
        float rowCount = floor(count / WIDTH);
        float row = floor(i / WIDTH), k = i - row * WIDTH;
        float t = row / rowCount * TAU + time * 0.05;
        vec3 p, q;
        for (int j = 0; j < 2; ++j) {
            float w = t + float(j) * 0.01, r = 2.0 + cos(3.0 * w);
            vec3 c = vec3(cos(2.0 * w) * r, sin(2.0 * w) * r, -sin(3.0 * w) * 1.35) * 43.0;
            if (j == 0) p = c; else q = c;
        }
        vec3 f = normalize(q - p);
        vec3 u = normalize(cross(f, vec3(0.0, 0.0, 1.0) + f.yzx * 0.01)), v = cross(f, u);
        float a = k / WIDTH * TAU + t * 5.0;
        float fat = 19.0 + 4.0 * sin(t * 12.0 - time * 3.0) + heard(abs(fract(t / TAU * 3.0) * 2.0 - 1.0)) * 13.0;
        vec3 o = u * cos(a) + v * sin(a);
        s.at = p + o * fat;
        s.spin = mat3(cross(f, o), o, f);
        s.size = vec3(6.6, 2.2, 3.4);
        s.at = turnY(time * 0.22) * s.at;
        s.spin = turnY(time * 0.22) * s.spin;
        float run = fract(row / rowCount * 4.0 - time * 0.300007068);
        s.hue = ramp(t / TAU * 2.0 + k / WIDTH * 0.15);
        s.heat = 0.45 + 1.3 * exp(-run * 9.0);
        return s;
    }
    if (shape == 5) {
        // A tiled desktop: four windows, their text and their borders.
        vec4 box[4];
        float swap = smoothstep(0.35, 0.65, abs(fract(time * 0.109976066) * 2.0 - 1.0));
        float split = mix(-30.0, 48.0, swap), mid = mix(16.0, -34.0, swap);
        box[0] = vec4(-178.0, -96.0, split - 4.0, 96.0);
        box[1] = vec4(split + 4.0, mid + 4.0, 178.0, 96.0);
        box[2] = vec4(split + 4.0, -96.0, mix(96.0, 108.0, swap) - 4.0, mid - 4.0);
        box[3] = vec4(mix(96.0, 108.0, swap) + 4.0, -96.0, 178.0, mid - 4.0);
        float share = n < 0.40 ? 0.0 : (n < 0.70 ? 1.0 : (n < 0.86 ? 2.0 : 3.0));
        vec2 span = share < 0.5 ? vec2(0.0, 0.40) : (share < 1.5 ? vec2(0.40, 0.70) : (share < 2.5 ? vec2(0.70, 0.86) : vec2(0.86, 1.0)));
        int w = int(share);
        vec4 b = box[w];
        float have = floor((span.y - span.x) * count), j = i - ceil(span.x * count);
        vec2 size = b.zw - b.xy;
        float columns = max(4.0, floor(sqrt(have * size.x / size.y))), rowsN = max(4.0, floor(have / columns));
        float cx = mod(j, columns), cy = min(floor(j / columns), rowsN - 1.0);
        vec2 pitch = size / vec2(columns, rowsN);
        s.at = vec3(b.x + (cx + 0.5) * pitch.x, b.w - (cy + 0.5) * pitch.y, float(w) * 7.0 - 10.0);
        bool border = cx < 0.5 || cx > columns - 1.5 || cy < 0.5 || cy > rowsN - 1.5;
        bool focused = w == int(mod(floor(time * 0.550039483), 4.0));
        vec3 own = w == 0 ? hueA.rgb : (w == 1 ? hueC.rgb : (w == 2 ? hueE.rgb : hueB.rgb));
        float lineLen = 0.25 + 0.7 * hash(cy * 3.7 + share * 17.0);
        bool text = mod(cy, 3.0) == 1.0 && cx > 1.5 && cx < columns * lineLen && hash(cx * 1.3 + cy * 7.1 + share) > 0.18;
        bool bar = w >= 1 && w != 1 && (rowsN - cy) < mix(0.2 + 0.65 * (0.5 + 0.5 * sin(floor(cx * 0.5) * 1.7 + time * 2.2)), 0.06 + 0.9 * heard(floor(cx * 0.5) * 2.0 / columns), min(energy * 4.0, 1.0)) * rowsN;
        s.size = vec3(pitch * 0.9, 1.5);
        s.hue = mix(sky.rgb, own, 0.18);
        s.heat = 0.3;
        if (w == 0 || w == 1) { if (text) { s.size.z = 6.0; s.hue = mix(ink.rgb, ramp(hash(cy + floor(cx * 0.2) * 5.0)), 0.8); s.heat = 0.8; } }
        else if (bar) { s.size.z = 7.0; s.hue = mix(own, hueD.rgb, 1.0 - cy / rowsN); s.heat = 0.85; }
        if (border) { s.size.z = 9.0; s.hue = own; s.heat = focused ? 1.7 : 0.5; }
        s.at.z += s.size.z * 0.5 + (focused ? 12.0 : 0.0) + s.at.x * s.at.x * 0.0009;
        return s;
    }
    if (shape == 6) {
        // A double helix.
        float strand = mod(i, 3.0);
        float t = floor(i / 3.0) / (count / 3.0);
        float y = (t - 0.5) * 420.0, a = t * TAU * 3.2 + time * 0.8;
        if (strand < 1.5) {
            float k = strand * 3.14159265;
            float wob = hash(i) * TAU;
            vec3 o = vec3(cos(wob), sin(wob * 1.7), sin(wob)) * (3.0 + hash(i + 0.4) * 8.0);
            s.at = vec3(cos(a + k) * 62.0, y, sin(a + k) * 62.0) + o;
            s.hue = strand < 0.5 ? mix(hueA.rgb, hueC.rgb, t) : mix(hueB.rgb, hueF.rgb, t);
            s.size = vec3(2.2 + hash(i + 0.1) * 3.0);
        } else {
            float rung = floor(t * 46.0) / 46.0, m = fract(t * 46.0) * 2.0 - 1.0;
            a = rung * TAU * 3.2 + time * 0.8;
            s.at = vec3(cos(a) * 62.0 * m, (rung - 0.5) * 420.0, sin(a) * 62.0 * m);
            s.hue = m < 0.0 ? hueD.rgb : hueE.rgb;
            s.size = vec3(3.0);
        }
        s.at = turnZ(1.05) * s.at;
        s.spin = turnY(time + i) * turnX(i * 0.7);
        s.heat = 0.45 + exp(-fract(t * 2.0 - time * 0.349981720) * 9.0) * 1.3;
        return s;
    }
    // 7: nothing yet, a shell far away.
    float y = 1.0 - 2.0 * hash(i), a = hash(i + 0.5) * TAU, r = sqrt(1.0 - y * y);
    s.at = vec3(cos(a) * r, y, sin(a) * r) * (500.0 + 300.0 * hash(i + 0.8));
    s.size = vec3(2.0);
    s.hue = ramp(hash(i));
    s.heat = 1.0;
    return s;
}

void MAIN()
{
    float i = float(INSTANCE_INDEX);
    Seat b = seat(shapeB, i);
    // Each cube leaves on its own beat; most of the flight is over by 1.
    float late = hash(i + 0.17) * 0.45;
    float t = clamp((morph - late) / 0.55, 0.0, 1.0);
    t = t * t * t * (t * (t * 6.0 - 15.0) + 10.0);
    vec3 at = b.at, size = b.size;
    mat3 spin = b.spin;
    hue = b.hue;
    heat = b.heat;
    if (t < 1.0) {
        Seat a = seat(shapeA, i);
        float fly = sin(t * 3.14159265);
        at = mix(a.at, b.at, t);
        // The crossing curls around the middle instead of cutting through it.
        vec3 w = vec3(sin(at.y * 0.021 + i * 0.0021), sin(at.z * 0.023 + 2.0), cos(at.x * 0.019 + i * 0.0013));
        at += w * fly * 58.0 + normalize(at + 1e-3) * fly * (26.0 + 70.0 * hash(i + 0.61));
        at = turnY(fly * 0.9) * at;
        size = mix(a.size, b.size, t) * (1.0 - fly * 0.35);
        // From one way of standing to the other, still square.
        float k = smoothstep(0.25, 0.75, t);
        vec3 sx = normalize(mix(a.spin[0], b.spin[0], k) + vec3(1e-4, 0.0, 2e-4));
        vec3 sz = normalize(cross(sx, mix(a.spin[1], b.spin[1], k) + vec3(1e-4, 3e-4, 0.0)));
        spin = mat3(sx, cross(sz, sx), sz) * turnX(t * TAU * 1.5) * turnY(t * TAU);
        hue = mix(a.hue, b.hue, t);
        heat = mix(a.heat, b.heat, t) + fly * 0.55;
    }

    // Each cube leaps to a band of its own, and all of them to the beat.
    float mine = heard(hash(i + 0.27));
    at += normalize(at + 1e-3) * (kick * (2.0 + 9.0 * hash(i + 0.49)) + mine * mine * 6.0 * hash(i + 0.83));
    heat += mine * 0.55 + kick * 0.3;

    // The blast, from the middle out.
    at += normalize(at + 1e-3) * blast * (50.0 + 120.0 * hash(i + 0.43));
    heat += blast * 0.9;

    // The hand in the water: pushed off the pointer's ray.
    vec3 off = at - CAMERA_POSITION;
    vec3 perp = off - ray * dot(off, ray);
    float d = length(perp);
    float push = touching * exp(-d * d * 0.00085);
    at += perp / max(d, 0.01) * push * 34.0 + vec3(0.0, 0.0, push * 20.0);
    spin = spin * turnX(push * 2.4) * turnZ(push * 1.7);
    heat += push * 0.9;

    turned = spin * NORMAL;
    vec3 v = at + spin * (VERTEX * 0.01 * size);
    world = v;
    POSITION = VIEWPROJECTION_MATRIX * vec4(v, 1.0);
}
