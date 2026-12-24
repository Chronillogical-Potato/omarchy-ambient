VARYING vec2 uv;
VARYING vec3 worldPos;
VARYING vec3 nrm;
VARYING float shellIdx;
VARYING float shiftMix;
VARYING float shiftCrest;

const float TAU = 6.28318530718;
const float PI = 3.14159265359;

void MAIN()
{
    float idx = float(INSTANCE_INDEX);
    float u = UV0.x;
    float v = UV0.y;
    float theta = mix(1.12, 1.98, idx / 2.0);
    float phi = u * TAU;
    float psi = v * TAU + flow * 0.22;
    float halfT = theta * 0.5;
    float ct = cos(halfT), st = sin(halfT);
    float cphi = cos(phi + psi), sphi = sin(phi + psi);
    float cpsi = cos(psi), spsi = sin(psi);

    vec4 q = rot4Shell * vec4(st * cphi, st * sphi, ct * spsi, ct * cpsi);
    vec4 dqu = rot4Shell * vec4(-st * sphi, st * cphi, 0.0, 0.0);
    vec4 dqv = rot4Shell * vec4(-st * sphi, st * cphi, ct * cpsi, -ct * spsi);
    q.w *= wScale;
    dqu.w *= wScale;
    dqv.w *= wScale;

    // Its place, and how it runs with u and v, as in strand.vert.
    float invW = 1.0 / (1.0 - q.w);
    vec3 u3 = q.xyz * invW;
    vec3 du3 = (dqu.xyz + u3 * dqu.w) * invW;
    vec3 dv3 = (dqv.xyz + u3 * dqv.w) * invW;

    float scale = 5.35 + 0.30 * bass;
    float maxR = 13.8;
    float c2 = maxR * maxR * 0.68;
    float s2 = scale * scale;
    float d2 = dot(u3, u3) * s2 + c2;
    float invR = scale * maxR / sqrt(d2);
    vec3 p = u3 * invR;
    vec3 pu = du3 - u3 * (dot(u3, du3) * s2 / d2);
    vec3 pv = dv3 - u3 * (dot(u3, dv3) * s2 / d2);

    nrm = normalize(cross(pu, pv) + vec3(0.0001, 0.0, 0.0));
    worldPos = p;
    uv = vec2(u, v);
    shellIdx = idx;

    if (shifting > 0.5) {
        float field = dot(normalize(p + vec3(0.0, 0.001, 0.0)), normalize(vec3(0.58, 0.68, 0.45))) * 0.52
                    + q.w * 0.35
                    + (length(p) / 14.0 - 0.5) * 0.22;
        float front = mix(-1.25, 1.25, smoothstep(0.0, 1.0, shiftP));
        shiftMix = smoothstep(front + 0.16, front - 0.16, field);
        float x = (field - front) / 0.12;
        shiftCrest = exp(-x * x) * sin(clamp(shiftP, 0.0, 1.0) * PI);
    } else {
        shiftMix = 1.0;
        shiftCrest = 0.0;
    }

    POSITION = VIEWPROJECTION_MATRIX * vec4(p, 1.0);
}
