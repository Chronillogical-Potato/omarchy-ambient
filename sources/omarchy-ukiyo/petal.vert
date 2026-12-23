VARYING vec2 spot;
VARYING vec4 tone;

float hash(float n) { return fract(sin(n * 12.9898 + 1.7) * 43758.5453); }

const float LAP = 6283.1853;    // scene.loop: `time` starts over here
void MAIN()
{
    float i = float(INSTANCE_INDEX), a = hash(i), b = hash(i + 0.31), c = hash(i + 0.67), e = hash(i + 0.93);
    vec3 at;
    float size, kind = 0.0;
    if (INSTANCE_INDEX < 260) {
        // Spray off the lip of the great wave.
        kind = 1.0;
        float t = fract(b + time * floor((0.35 + 0.3 * c) * LAP + 0.5) / LAP);
        float z = -22.0 + 66.0 * a;
        float top = wave.y * smoothstep(58.0, 30.0, z) * smoothstep(-62.0, -6.0, z);
        vec3 lip = vec3(wave.x + wave.z * (top * 0.85 + 4.0) - wave.z * 0.0035 * (z - 8.0) * (z - 8.0), top * 0.80, z);
        at = lip + vec3(wave.z * (4.0 + 20.0 * c) * t, (13.0 * e - 1.0) * t - 26.0 * t * t, (a - 0.5) * 8.0 * t);
        size = (0.14 + 0.55 * c * c) * smoothstep(1.0, 0.7, t) * smoothstep(7.0, 15.0, top);
    } else {
        // Petals on the wind; whoever points makes a gust.
        vec3 room = vec3(190.0, 66.0, 130.0);
        vec3 cell = vec3(a, b, c) * room;
        cell.x += blown * floor((0.7 + 0.6 * e) * 64.0 + 0.5) / 64.0 + sin(time * 0.8 + i) * 2.5;
        cell.y -= time * floor((1.4 + 1.8 * e) * LAP / room.y + 0.5) * room.y / LAP + cos(time * 1.1 + i * 2.0) * 1.2;
        at = mod(cell, room) + vec3(-95.0, 0.0, -52.0);
        vec3 off = at - eye, away = off - aim * max(dot(off, aim), 0.0);
        float d = length(away);
        vec3 out_ = away / max(d, 0.3);
        at += (out_ * 9.0 + cross(aim, out_) * 7.0) * exp(-d * d * 0.012) * hand;
        size = 0.42 + 0.42 * e;
    }
    float t1 = time * floor((1.2 + 1.6 * a) * 1000.0 + 0.5) * 0.001 + i, t2 = time * floor((0.8 + b) * 1000.0 + 0.5) * 0.001 + i * 1.7;
    vec3 right = normalize(cross(CAMERA_DIRECTION, vec3(0.0, 1.0, 0.0))), up = cross(right, CAMERA_DIRECTION);
    spot = VERTEX.xy * 0.02;
    vec2 q = spot;
    if (kind < 0.5) {
        q = vec2(cos(t2) * q.x - sin(t2) * q.y, sin(t2) * q.x + cos(t2) * q.y);
        q.y *= 0.35 + 0.65 * abs(cos(t1));
    }
    tone = vec4(kind, e, cos(t1), smoothstep(1.5, 8.0, distance(at, eye)));
    POSITION = VIEWPROJECTION_MATRIX * vec4(at + (right * q.x + up * q.y) * size * tone.w, 1.0);
}
