VARYING vec3 world;
VARYING vec3 turned;
VARYING vec2 at;
VARYING vec3 lamps;

@common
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
    vec3 base = mix(mix(sky.rgb, ink.rgb, 0.08) * 0.42 + 0.004, mix(sky.rgb, vec3(0.055, 0.060, 0.075), 0.90) * 0.62, light) * (0.72 + 0.56 * grit);
    base *= 1.0 - 0.32 * exp(-(side - 1.6) * (side - 1.6) / 0.81);
    // It has rained: water stands in long shallow pools.
    float pool = smoothstep(0.34, 0.66, lapnoise(vec2(along * 0.044921875, at.y * 0.55 + 7.0), 276.0) * 0.65 + lapnoise(vec2(along * 0.169921875, at.y * 1.5), 1044.0) * 0.35);
    float face = max(look.y, 0.0), wet = mix(0.45, 1.0, pool), mirror = wet * mix(0.10, 0.80, pow(1.0 - face, 3.0));
    float x = at.x, k = along / GATE;
    vec3 tube = tint(k), glow = vec3(0.0);
    float near = 0.35 + 0.9 * exp(-x * x / 260.0) + 1.1 * wave(x) + 0.5 * nitro;
    // Kerbs in two colors, a tube along the inner edge of each, and the dashes between lanes.
    float kerb = band(side - 6.32, 0.36), stripe = smoothstep(-0.25, 0.25, sin(along * 6.2831853 / 6.0)) ;
    vec3 paint_ = mix(mix(ink.rgb, vec3(1.0), 0.5), gas(mix(hueF.rgb, hueB.rgb, 0.2)), mix(stripe, 0.5, smoothstep(0.6, 1.5, rise.z) * 0.5));
    base = mix(base, paint_ * mix(0.16, 0.45, light), kerb);
    glow += paint_ * kerb * 0.10 * near * power();
    float rail = side - 5.86, core = band(rail, 0.030);
    glow += tube * (core * 1.9 + exp(-abs(rail) * 7.0) * 0.22) * near * mix(1.0, 0.55, light);
    base *= 1.0 - 0.7 * light * core;
    float dash = band(side - 2.05, 0.050) * smoothstep(0.02, 0.10, abs(fract(along / 12.0) - 0.5) - 0.20);
    glow += mix(tube, ink.rgb, 0.35) * dash * (0.35 + 0.5 * near) * mix(1.0, 0.5, light);
    // Arrows down the middle: they run ahead of the car and point the way.
    float v = fract((along + side * 0.8) / 8.0 - time * 1.2) , arrow = smoothstep(0.80, 0.90, v) * smoothstep(1.0, 0.95, v) * step(side, 1.25) * smoothstep(3.0, 14.0, x) * exp(-max(x - 10.0, 0.0) / (28.0 + 40.0 * nitro));
    glow += tube * arrow * (0.5 + 0.9 * kick + 0.8 * nitro) * mix(0.8, 0.5, light);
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
