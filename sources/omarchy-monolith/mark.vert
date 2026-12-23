VARYING vec3 world;
VARYING vec3 turned;
VARYING vec2 stroke;
VARYING vec2 cell;

float hash(vec2 p, float k) { return fract(sin(dot(p, vec2(12.9898, 78.233)) + k * 37.719) * 43758.5453); }

mat3 turn(vec3 a, float r)
{
    float s = sin(r), c = cos(r), o = 1.0 - c;
    return mat3(o * a.x * a.x + c, o * a.x * a.y + a.z * s, o * a.z * a.x - a.y * s,
                o * a.x * a.y - a.z * s, o * a.y * a.y + c, o * a.y * a.z + a.x * s,
                o * a.z * a.x + a.y * s, o * a.y * a.z - a.x * s, o * a.z * a.z + c);
}

void MAIN()
{
    cell = UV1;
    stroke = UV0;
    vec3 v = VERTEX;
    vec3 n = NORMAL;
    if (burst > 0.0) {
        vec3 center = vec3(cell, 0.0);
        vec3 rnd = vec3(hash(cell, seed), hash(cell, seed + 1.0), hash(cell, seed + 2.0));
        vec3 axis = normalize(rnd - 0.5 + 1e-3);
        mat3 m = turn(axis, burst * (3.0 + rnd.x * 7.0));
        vec3 out_ = normalize(vec3(cell * 0.16, (rnd.z - 0.5) * 2.4)) * (3.5 + rnd.y * 8.5);
        // A swirl on the way out, unwound on the way back.
        float a = burst * 0.7;
        vec3 c = center + out_ * burst;
        c.xy = mat2(cos(a), sin(a), -sin(a), cos(a)) * c.xy;
        v = m * (v - center) + c;
        n = m * n;
    }
    world = (MODEL_MATRIX * vec4(v, 1.0)).xyz;
    turned = normalize(mat3(MODEL_MATRIX) * n);
    POSITION = MODELVIEWPROJECTION_MATRIX * vec4(v, 1.0);
}
