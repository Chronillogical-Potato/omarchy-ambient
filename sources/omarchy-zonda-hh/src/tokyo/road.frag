VARYING vec3 world;
VARYING vec3 turned;
VARYING vec2 at;
VARYING vec3 lamps;

@common
@street
/*N*/SHARED_VARS { float reach; };
void DIRECTIONAL_LIGHT() { SHARED.reach = SHADOW_CONTRIB; }
void AMBIENT_LIGHT() {}
void SPECULAR_LIGHT() {}

/*n*/float band(float d, float wide) { float a = fwidth(d) + 1e-4; return 1.0 - smoothstep(wide, wide + a * 1.5, abs(d)); }
/*N*/void MAIN() { SHARED.reach = 1.0; BASE_COLOR = vec4(1.0); }
void POST_PROCESS()
/*n*//*F*/void MAIN()
/*f*/{
    vec3 look = CAMERA_POSITION - world, n = vec3(0.0, 1.0, 0.0);
    float away = length(look), along = here.x + at.x, side = abs(at.y);
    look /= away;
    float fine = smoothstep(0.10, 0.02, fwidth(at.y)), hush = smoothstep(90.0, 20.0, away);
    // Asphalt, drawn out by the speed, darker where the tyres run.
    float grit = (fine > 0.0 ? mix(0.5, lapnoise(vec2(along * 1.3125, at.y * 46.0), 8064.0), fine) : 0.5) * 0.6 + (hush > 0.0 ? mix(0.5, lapnoise(vec2(along * 0.3515625, at.y * 9.0), 2160.0), hush) : 0.5) * 0.4;
    vec3 base = mix(mix(sky.rgb, ink.rgb, 0.08) * 0.40 + 0.004, mix(sky.rgb, vec3(0.055, 0.060, 0.075), 0.90) * 0.62, light) * (0.72 + 0.56 * grit);
    float rut = abs(abs(side - 2.9) - 1.4) - 0.75;
    base *= 1.0 - 0.26 * exp(-rut * rut / 0.16);
    // The deck comes in spans of 24 m, with a steel joint between them.
    float gap = abs(fract(along / 24.0 + 0.5) - 0.5) * 24.0, thin_ = fwidth(along) + 1e-4, joint = smoothstep(0.07 + thin_, 0.05, gap) * min(1.0, 0.12 / thin_);
    base *= 1.0 - 0.7 * joint;
    // It has rained: water stands in long shallow pools.
    float pool = smoothstep(0.34, 0.66, lapnoise(vec2(along * 0.041666667, at.y * 0.55 + 7.0), 256.0) * 0.65 + lapnoise(vec2(along * 0.166666667, at.y * 1.5), 1024.0) * 0.35);
    float face = max(look.y, 0.0), wet = mix(0.45, 1.0, pool) * (1.0 - joint), mirror = wet * mix(0.10, 0.80, pow(1.0 - face, 3.0));
    float x = at.x, k = along / GATE;
    vec3 tube = tint(k), glow = vec3(0.0), white = mix(mix(ink.rgb, vec3(1.0), 0.6) * 0.30, vec3(0.92), light);
    float near = 0.35 + 0.9 * exp(-x * x / 260.0) + 1.1 * wave(x) + 0.5 * nitro;
    // Four lanes, as on the expressway: long dashes between them, a line along each edge,
    // a tube of light outside it.
    float dash = max(band(at.y, 0.075), band(side - 2.9, 0.075)) * smoothstep(0.02, 0.06, abs(fract(along / 16.0) - 0.5) - 0.22), edge = band(side - 5.72, 0.085);
    float worn = 0.70 + 0.30 * grit, paint_ = max(dash, edge) * worn;
    // The name of the place, painted along two of the lanes, to be read as it comes near.
    float s = along - 210.0, place = floor(s / 384.0), u = s - place * 384.0;
    vec2 w = vec2((at.y - (mod(place, 2.0) < 0.5 ? -1.45 : 1.45)) / 2.3 + 0.5, 1.0 - u / 26.0);
    if (w.x > 0.01 && w.x < 0.99 && w.y > 0.0) {
        float word = mod(place, 8.0);
        paint_ = max(paint_, textureLod(words, vec2((word + w.x) / 8.0, 1.0 - w.y * 0.5), clamp(log2(max(fwidth(at.y) * 60.0, 1.0)), 0.0, 5.0)).r * worn);
    }
    base = mix(base, white * 0.55, paint_ * mix(0.85, 0.75, light));
    glow += white * paint_ * (0.20 + 0.35 * near) * mix(1.0, 0.1, light);
    float rail = side - 6.20, core = band(rail, 0.035);
    glow += tube * (core * 1.9 + exp(-abs(rail) * 6.0) * 0.24) * near * mix(1.0, 0.55, light);
    base *= 1.0 - 0.7 * light * core;
    // The street in the wet: signs and windows, drawn long towards whoever looks.
    vec3 r = vec3(-look.x, look.y, -look.z);
    r.y += (grit - 0.5) * 0.05 * hush;
    glow += street(vec3(at.x, 0.0, 0.0), r, at.y, mix(0.30, 0.05, pool)) * mirror * 1.5 * mix(1.0, 0.7, light) * smoothstep(170.0, 60.0, away);
    // Arrows down the middle, while the nitro burns.
    float v = fract((along + side * 0.8) / 8.0 - time * 1.2), arrow = smoothstep(0.80, 0.90, v) * smoothstep(1.0, 0.95, v) * step(abs(at.y), 1.25) * smoothstep(3.0, 14.0, x) * exp(-max(x - 10.0, 0.0) / (28.0 + 40.0 * nitro));
    glow += tube * arrow * (0.35 * kick + 0.8 * nitro) * mix(0.8, 0.5, light);
    // The dark under the car, and its own light on the road around it.
    vec2 c = world.xz;
    float under = length(max(abs(c - vec2(0.05, 0.0)) - vec2(1.85, 0.72), 0.0)), dark = 1.0 - smoothstep(0.0, 0.42, under);
    float ao = 1.0 - 0.88 * dark;
    vec3 col = base * (sunshine() * sun.y * /*N*/SHARED.reach/*n*//*F*/1.0/*f*/ + shade(n) + lamps * 1.2) * ao;
    vec3 halo = gas(hueA.rgb) * exp(-under * under * 3.2) * (0.34 + 0.9 * bass + 0.7 * nitro) * mix(0.55, 0.30, light);
    glow += halo * (0.35 + 0.65 * grit);
    vec2 q = vec2(c.x - 2.1, abs(c.y) - 0.70);
    float beam = q.x > 0.0 ? exp(-q.y * q.y / ((0.25 + q.x * 0.22) * (0.25 + q.x * 0.22))) * smoothstep(0.0, 0.9, q.x) / (1.0 + q.x * q.x * 0.020) : 0.0;
    glow += (base * 3.0 + 0.02) * vec3(1.0, 0.96, 0.90) * beam * mix(1.0, 0.10, light) * (1.0 + 0.6 * nitro);
    vec2 r2 = vec2((c.x + 2.9) * 0.55, c.y * 0.8);
    glow += (base * 2.0 + 0.015) * vec3(1.0, 0.05, 0.03) * exp(-dot(r2, r2)) * smoothstep(-1.5, -2.6, c.x) * (0.8 + 3.5 * rise.w) * mix(1.0, 0.4, light);
    col += glow;
    // Far off it goes over into the haze.
    col = mix(col, heaven(vec3(-look.x, 0.03, -look.z)), smoothstep(110.0, 255.0, away));
/*N*/    COLOR_SUM = vec4(col, 1.0 - mirror * 0.62 * smoothstep(255.0, 60.0, away));
/*n*//*F*/    FRAGCOLOR = vec4(col, 1.0 - mirror * 0.62 * smoothstep(255.0, 60.0, away));
/*f*/}
