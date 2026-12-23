VARYING vec2 spot;
VARYING float clear;

@track
// The lane the car was in, x meters behind.
float lane(float x) { float b = clamp(-x / 3.0, 0.0, 14.99); int i = int(b), j = i + 1; return mix(past[i / 4][i % 4], past[j / 4][j % 4], b - float(i)); }
void MAIN()
{
    // UV0: how far behind, 0..1, and across the ribbon; UV1: the lamp's height and side.
    float x = -2.08 - 43.0 * UV0.x, wide = mix(0.034, 0.012, UV0.x) * (1.0 + 0.8 * rise.w);
    vec2 m = middle(x);
    vec3 p = vec3(x, UV1.x + m.y + UV0.x * 0.10, UV1.y + m.x + here.w + (lane(x) - here.w));
    vec3 to = normalize(CAMERA_POSITION - p), up = normalize(cross(vec3(1.0, 0.0, 0.0), to));
    spot = UV0;
    clear = smoothstep(1.0, 3.6, length(CAMERA_POSITION - p));
    VERTEX = p + up * (UV0.y - 0.5) * 2.0 * wide * (1.0 + UV0.x);
    POSITION = VIEWPROJECTION_MATRIX * vec4(VERTEX, 1.0);
}
