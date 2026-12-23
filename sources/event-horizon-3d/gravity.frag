VARYING vec3 dir;

const float INNER = 2.7;
const float OUTER = 11.5;

float hash(vec3 p) { p = fract(p * vec3(0.1031, 0.1030, 0.0973)); p += dot(p, p.yxz + 33.33); return fract((p.x + p.y) * p.z); }
float noise(vec3 p)
{
    vec3 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    vec2 o = vec2(0.0, 1.0);
    return mix(mix(mix(hash(i), hash(i + o.yxx), f.x), mix(hash(i + o.xyx), hash(i + o.yyx), f.x), f.y),
               mix(mix(hash(i + o.xxy), hash(i + o.yxy), f.x), mix(hash(i + o.xyy), hash(i + o.yyy), f.x), f.y), f.z);
}

// Gas at radius r, sheared by its own orbit. Two copies take turns, each
// started over before the shear winds it too tight.
float gas(float r, float a, float invR15)
{
    float sum = 0.0;
    for (int k = 0; k < 2; ++k) {
        float age = fract(spin * 0.062547893 + float(k) * 0.5);
        float w = 1.0 - abs(age * 2.0 - 1.0);
        if (w <= 1e-4) continue;
        float turn = a + (age - 0.5) * 91.52 * invR15;
        vec3 q = vec3(cos(turn) * 3.0, sin(turn) * 3.0, r * 2.6 + float(k) * 17.0);
        float n = noise(q) * 0.45 + noise(q * vec3(2.3, 2.3, 2.9)) * 0.32 + noise(q * vec3(4.1, 4.1, 7.0)) * 0.23;
        sum += n * w;
    }
    return sum;
}

// How loud the music is at t, from its lowest band (0) to its highest (1).
float heard(float t)
{
    float b = clamp(t, 0.0, 1.0) * 15.0;
    int i = int(b), j = min(i + 1, 15);
    return mix(spectrum[i / 4][i % 4], spectrum[j / 4][j % 4], b - float(i));
}

// Color and opacity of the disk where a ray going along v crosses it at p.
vec4 disk(vec3 p, vec3 v)
{
    float r2 = dot(p.xz, p.xz);
    if (r2 < INNER * INNER || r2 > OUTER * OUTER) return vec4(0.0);
    float invR = inversesqrt(r2), r = r2 * invR;
    float a = atan(p.z, p.x);
    float n = gas(r, a, invR * sqrt(invR));
    float t = (r - INNER) / (OUTER - INNER);
    float body = smoothstep(0.0, 0.05, t) * smoothstep(1.0, 0.45, t);
    float density = clamp(body * (smoothstep(0.24, 0.72, n) * 1.35 + 0.12), 0.0, 1.0);
    float ringlet = 0.78 + 0.22 * sin(r * 9.0 + n * 5.0);

    // The side turning toward the eye is brighter, the other dimmer.
    vec3 orbit = vec3(-p.z, 0.0, p.x) * invR;
    float speed = 0.40 * sqrt(INNER * invR);
    float invDop = 1.0 / (1.0 + speed * dot(orbit, v));
    float beam = invDop * invDop * invDop;
    // Light climbing out loses strength.
    beam *= sqrt(max(0.0, 1.0 - invR)) * 1.15;

    vec3 hot = mix(hueD.rgb, vec3(1.0), 0.55);
    vec3 c = mix(hot, hueA.rgb, smoothstep(0.0, 0.26, t));
    c = mix(c, hueB.rgb, smoothstep(0.24, 0.62, t));
    c = mix(c, hueE.rgb, smoothstep(0.62, 1.0, t));
    float heat = mix(2.3, 0.75, smoothstep(0.0, 0.6, t)) * (0.4 + n * 1.1) * ringlet;
    heat *= 0.95 + heard(t) * 1.7;
    float d = r - shock;
    if (shock < 14.0 && abs(d) < 3.0)
        heat += exp(-d * d * 1.6) * 2.6 * smoothstep(14.0, 5.0, shock);
    heat += flare * 0.9 * (1.0 - t);
    // Bright gas keeps its color instead of burning out to white.
    float glow = heat * beam;
    glow = glow / (1.0 + glow * 0.34);
    c = mix(c, c * c * 1.15, smoothstep(0.1, 0.5, t) * 0.4);
    return vec4(mix(c * glow, c * (0.55 + 0.3 * beam), light), density);
}

vec3 heavens(vec3 d)
{
    // Round and back in one lap of the clock, at the pace it had.
    vec3 drift = vec3(sin(time * 0.001), 0.0, cos(time * 0.001)) * 5.0;
    float warp = noise(d * 2.2 + drift) * 0.6 + noise(d * 5.0) * 0.4;
    float cloud = smoothstep(0.42, 0.85, noise(d * 3.0 + warp * 2.2 + 4.0) * 0.65 + noise(d * 7.5 + warp) * 0.35);
    vec3 hue = mix(mix(hueA.rgb, hueB.rgb, smoothstep(0.35, 0.65, warp)), hueC.rgb, smoothstep(0.5, 0.85, noise(d * 1.7 + 9.0)));
    vec3 col = sky.rgb * mix(0.42, 1.0, light) + hue * cloud * 0.20 * (1.0 - light);
    col = mix(col, mix(sky.rgb, hue, 0.4), cloud * 0.5 * light);
    if (light < 1.0) {
        vec3 a = abs(d);
        vec2 uv = a.x > a.y && a.x > a.z ? d.yz / a.x : (a.y > a.z ? d.xz / a.y : d.xy / a.z);
        float side = a.x > a.y && a.x > a.z ? sign(d.x) : (a.y > a.z ? 3.0 * sign(d.y) : 5.0 * sign(d.z));
        for (int i = 0; i < 3; ++i) {
            vec2 g = uv * (38.0 + float(i) * 46.0);
            float s = hash(vec3(floor(g), side + float(i) * 11.0 + 50.0));
            if (s < 0.955) continue;
            float star = smoothstep(0.30, 0.0, length(fract(g) - 0.5 - (fract(s * vec2(71.0, 137.0)) - 0.5) * 0.4));
            vec3 tint = mix(vec3(1.0), mix(hueD.rgb, hueC.rgb, fract(s * 311.0)), 0.45);
            col += tint * star * (2.4 - float(i) * 0.6) * (0.65 + 0.35 * sin(time * 1.7 + s * 900.0)) * (1.0 - light);
        }
    }
    return col;
}

void MAIN()
{
    vec3 p = CAMERA_POSITION * 0.1;
    vec3 v = normalize(dir);
    // Nothing bends much out here: jump to where it starts to.
    float along = -dot(p, v);
    float reach = 17.0 * 17.0 - (dot(p, p) - along * along);
    if (dot(p, p) > 289.0 && reach > 0.0) p += v * max(0.0, along - sqrt(reach));

    vec3 h = cross(p, v);
    float h2 = dot(h, h);
    vec3 col = vec3(0.0);
    float through = 1.0;
    float haze = 0.0;
    float closest = 100.0;
    bool fell = false;
    float stepScale = 170.0 / float(steps);
    float breathGain = 0.022 / max(jets, 0.05);

    for (int i = 0; i < steps; ++i) {
        float r2 = dot(p, p);
        if (r2 < 1.0) { fell = true; break; }
        if (r2 > 324.0 && dot(p, v) > 0.0) break;
        float r = sqrt(r2), invR = 1.0 / r;
        closest = min(closest, r);
        float dt = clamp((r - 0.75) * 0.11, 0.035, 1.1) * stepScale;
        // A photon's path around a Schwarzschild hole.
        float invR2 = invR * invR;
        vec3 v1 = v - (1.5 * h2 * dt * invR2 * invR2 * invR) * p;
        vec3 q = p + (v + v1) * (0.5 * dt);

        if (p.y * q.y < 0.0 && through > 0.02) {
            vec4 d = disk(mix(p, q, p.y / (p.y - q.y)), normalize(v1));
            col += d.rgb * d.a * through;
            through *= 1.0 - d.a * 0.93;
        }

        // The jets: thin at the poles, wider and fainter as they climb.
        vec3 mid = (p + q) * 0.5;
        float up = abs(mid.y);
        if (up > 1.0) {
            float wide = 0.10 + up * 0.055, w2 = wide * wide, xz2 = dot(mid.xz, mid.xz);
            if (xz2 < 14.0 * w2)
                haze += exp(-xz2 / w2 - up * 0.13) * smoothstep(1.0, 2.4, up) * dt * through
                      * (0.7 + 0.5 * sin(up * 2.6 - time * 9.0));
        }
        // A breath of light off the inner disk.
        float breathExp = mid.y * mid.y * 7.0 + (r - 3.0) * (r - 3.0) * 0.14;
        if (breathExp < 14.0)
            haze += exp(-breathExp) * (dt * breathGain * through);

        p = q;
        v = v1;
    }

    vec3 jet = mix(hueC.rgb, vec3(1.0), 0.25);
    if (!fell) {
        col += heavens(normalize(v)) * through;
    } else {
        // On light themes the hole is still the darkest thing there is.
        col += mix(vec3(0.0), ink.rgb * 0.05, light) * through;
    }
    col += jet * haze * jets * mix(1.5, 0.0, light);
    col = mix(col, hueC.rgb * 0.8, clamp(haze * jets * light, 0.0, 0.8));
    // The photon ring, too thin to be caught by steps alone.
    if (!fell) {
        float dr = (closest - 1.5) * 9.0;
        if (abs(dr) < 4.0)
            col += mix(hueD.rgb, vec3(1.0), 0.5) * exp(-dr * dr) * (0.9 + flare) * mix(1.0, 0.2, light);
    }
    FRAGCOLOR = vec4(col, 1.0);
}
