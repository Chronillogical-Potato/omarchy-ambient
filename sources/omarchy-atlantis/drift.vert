VARYING vec2 spot;
VARYING vec4 tone;

float hash(float n) { return fract(sin(n * 12.9898 + 1.7) * 43758.5453); }

void MAIN()
{
    float i = float(INSTANCE_INDEX), a = hash(i), b = hash(i + 0.31), c = hash(i + 0.67), size;
    vec3 at;
    vec3 eye = CAMERA_POSITION;
    float what = 0.0;
    if (INSTANCE_INDEX == 0) {
        // The lantern's halo.
        what = 2.0;
        at = lamp;
        size = 9.0 + kick * 2.5;
    } else if (INSTANCE_INDEX < 26) {
        // What it leaves behind as it moves.
        what = 1.0;
        float t = fract(b + time * floor((0.35 + 0.2 * c) * 15079.6447 + 0.5) / 15079.6447);
        at = lamp + vec3((a - 0.5) * 1.4 + sin(time * 3.0 + i) * 0.4 * t, t * 12.0, (c - 0.5) * 1.4);
        size = (0.06 + 0.16 * c * c) * (0.6 + 0.8 * t) * smoothstep(1.0, 0.7, t);
    } else if (INSTANCE_INDEX < 170) {
        // Strings of bubbles from cracks in the floor.
        if (c > 0.55 + load * 0.45) {
            spot = vec2(0.0); tone = vec4(0.0);
            POSITION = vec4(2.0, 2.0, 2.0, 1.0);
            return;
        }
        what = 1.0;
        float spring = floor(a * 5.0), t = fract(b + time * floor((0.05 + 0.03 * c) * 15079.6447 + 0.5) / 15079.6447);
        at = vec3((spring - 2.0) * 15.0 + sin(time * 2.0 + i) * 0.7 * t, t * 64.0, 6.0 * sin(spring * 2.0) - 4.0 + cos(time * 1.7 + i) * 0.7 * t);
        size = (0.10 + 0.36 * c * c) * (0.5 + 0.8 * t) * smoothstep(1.0, 0.9, t);
    } else {
        vec3 cell = vec3(a, b, c) + time * floor((vec3(0.006, -0.004, 0.003) * (0.5 + a)) * 15079.6447 + 0.5) / 15079.6447;
        at = (fract(cell - eye / vec3(130.0, 80.0, 130.0)) - 0.5) * vec3(130.0, 80.0, 130.0) + eye;
        if (at.y < 0.3) {
            spot = vec2(0.0); tone = vec4(0.0);
            POSITION = vec4(2.0, 2.0, 2.0, 1.0);
            return;
        }
        size = 0.05 + 0.08 * hash(i + 0.5);
    }
    float eyeDist = distance(at, eye);
    float fade = what > 1.5 ? 1.0 : smoothstep(2.0, 9.0, eyeDist) * exp(-eyeDist * 0.012);
    if (size <= 0.0 || fade <= 0.0005) {
        spot = vec2(0.0); tone = vec4(0.0);
        POSITION = vec4(2.0, 2.0, 2.0, 1.0);
        return;
    }
    vec3 right = normalize(cross(CAMERA_DIRECTION, vec3(0.0, 1.0, 0.0))), up = cross(right, CAMERA_DIRECTION);
    spot = VERTEX.xy * 0.02;
    float ring = 0.0;
    if (age <= 20.0) {
        float r = distance(at, from) - age * 46.0;
        if (abs(r) < 18.0) ring = exp(-r * r * 0.03) * exp(-age * 0.6);
    }
    float near = 1.0 / (1.0 + dot(at - lamp, at - lamp) * 0.02);
    tone = vec4(what, near, ring, fade);
    POSITION = VIEWPROJECTION_MATRIX * vec4(at + (right * spot.x + up * spot.y) * size * (1.0 + ring * 1.5), 1.0);
}
