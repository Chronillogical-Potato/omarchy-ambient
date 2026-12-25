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
// The bridge of the gods: "of three colors, and very strong, and made with more craft and
// cunning than other works". Three strands of the northern light, plaited as the carvers
// of the ships did it, in a floor as clear as ice; runes run along both sides.
/*N*/void MAIN() { SHARED.reach = 1.0; BASE_COLOR = vec4(1.0); }
void POST_PROCESS()
/*n*//*F*/void MAIN()
/*f*/{
    vec3 look = CAMERA_POSITION - world, n = vec3(0.0, 1.0, 0.0);
    float away = length(look), along = here.x + at.x, side = abs(at.y), x = at.x;
    look /= away;
    float px = fwidth(at.y) + 1e-4, lx = fwidth(along) + 1e-4, face = max(look.y, 0.0), hush = smoothstep(120.0, 40.0, away);
    float near = 0.50 + 0.7 * exp(-x * x / 300.0) + 1.1 * wave(x) + 0.5 * nitro;
    // Clear ice, with the dark under it and a few veins.
    float vein = lapnoise(vec2(along * 0.09375, at.y * 0.8 + 5.0), 576.0);
    vec3 base = mix(mix(sky.rgb * 0.30, sky.rgb * 0.18 + hueA.rgb * 0.05, vein), mix(sky.rgb, vec3(0.36, 0.50, 0.64), 0.70) * (0.24 + 0.14 * vein), light);
    vec3 glow = vec3(0.0);
    float solid_ = 0.0;
    // Light that streams along it, drawn out by the speed: the higher the look, the more colors.
    float film = shimmer(along, at.y) + 0.50 * face + 0.16 * look.z + 0.30 * vein;
    float bent = at.y + 0.5 * sin(along * 6.2831853 / 64.0 + time * 0.4) + vein * 1.2;
    float stream = lapnoise(vec2(along * 0.09375 - time * 2.4, bent * 1.7), 576.0), thread = px < 0.16 ? lapnoise(vec2(along * 0.1875 - time * 5.1, bent * 7.0), 1152.0) : 0.5;
    float flow = smoothstep(0.30, 0.90, stream), beam_ = pow(smoothstep(0.50, 1.0, thread), 2.0) * smoothstep(0.16, 0.05, px);
    glow += (bow(film + 0.25 * stream) * flow * 0.62 + mix(bow(film + 0.12), vec3(1.0), 0.35) * beam_ * (0.35 + 0.65 * flow) * 0.85) * (0.55 + 0.75 * mid + 0.4 * wave(x) + 0.55 * nitro) * near;
    // The three strands. Each passes over one and under the next.
    vec3 off, high;
    const float TURN = 6.2831853 / 24.0;
    for (int i = 0; i < 3; ++i) {
        float a = along * TURN + float(i) * 2.0943951, slope = 3.25 * TURN * cos(a);
        off[i] = (at.y - 3.25 * sin(a)) / sqrt(1.0 + slope * slope);
        high[i] = sin(2.0 * a);
    }
    float soft = max(px, lx * 0.6), wide = 0.66;
    for (int i = 0; i < 3; ++i) {
        int j = i == 2 ? 0 : i + 1, k = i == 0 ? 2 : i - 1;
        float t = float(i) / 3.0, d = off[i], loud = heard(0.08 + 0.36 * float(i));
        // Dark on both sides of the one that lies over it.
        float under = 1.0;
        if (high[j] > high[i]) under *= smoothstep(wide + 0.10, wide + 0.24 + soft, abs(off[j]));
        if (high[k] > high[i]) under *= smoothstep(wide + 0.10, wide + 0.24 + soft, abs(off[k]));
        vec3 hue = bow(t + film * 0.55);
        // A ribbon with a border and a line cut down its middle, and beads of light that run along it.
        float q = abs(d), on = smoothstep(wide + soft, wide - soft, q) * under;
        float rim = smoothstep(0.05 + soft, 0.015, abs(q - wide + 0.06)) + 0.45 * exp(-abs(q - wide + 0.06) * 9.0), cut_ = smoothstep(0.02, 0.10 + soft, q);
        // Inside it is a curtain, too: rays from one border to the other.
        float weft = lx < 0.5 && on > 0.0 ? mix(0.5, lapnoise(vec2(along * 1.875 + d * 1.5 + t * 90.0, time * 0.8 + t * 5.0), 11520.0), smoothstep(0.5, 0.15, lx)) : 0.5;
        float run = fract(along / 48.0 - time * (0.55 + 0.12 * float(i)) + t), pulse = pow(run, 6.0) * smoothstep(1.0, 0.93, run);
        glow *= 1.0 - 0.45 * on;
        glow += mix(hue, bow(t + film * 0.55 + 0.16), 0.5 + 0.5 * d / wide) * on * (0.55 * rim + (0.10 + 0.55 * weft * weft + 0.55 * loud * weft) * (0.35 + 0.65 * cut_) + 1.1 * pulse * (0.4 + loud)) * near;
        solid_ = max(solid_, on);
        // The light it throws to one side in rays, as a curtain seen from under it.
        float way = i == 1 ? -1.0 : 1.0, s = d * way - wide * 0.8, ray = s < -0.05 || under <= 0.0 ? 0.0 : lapnoise(vec2(along * 0.9375 + t * 40.0 + at.y * 0.35, time * 0.6 + t * 9.0), 5760.0);
        float veil = smoothstep(-0.05, 0.25, s) * exp(-max(s, 0.0) / (0.50 + 2.9 * mix(0.40, ray * ray, hush)));
        glow += bow(t + film * 0.55 + 0.05 + 0.05 * s) * veil * under * (0.42 + 0.75 * loud) * (0.30 + 1.0 * ray) * near;
    }
    // Runes between two lines on each side: they burn as the car comes by and with the notes.
    float z = side - 5.62, line_ = band(abs(z) - 0.50, 0.030);
    float cell = floor(along * 35.0 / 32.0), seen = smoothstep(0.34, 0.10, max(px, lx * 0.5));
    vec2 uv = vec2(along / 32.0, 0.5 - z / 0.80);
    if (at.y < 0.0) uv.x = -uv.x;
    float cut = abs(z) < 0.40 ? mix(0.22, texture(runes, uv).r, seen) : 0.0;
    float call = 0.35 + 0.9 * exp(-pow((x - 4.0) / 14.0, 2.0)) + 1.6 * wave(x) + 1.1 * heard(fract(cell * 0.381966)) ;
    vec3 fire = mix(gas(mix(hueD.rgb, hueF.rgb, 0.35)), bow(film + 0.5), 0.35);
    glow *= 1.0 - 0.80 * step(abs(z), 0.50);
    glow += fire * (cut * call * 1.15 + line_ * 0.55 * near) * mix(1.0, 0.9, light);
    solid_ = max(solid_, max(cut, line_));
    // The edge it ends in.
    float brink = side - 6.55;
    glow += bow(film + 0.12) * (band(brink, 0.05) * 1.5 + exp(-abs(brink) * 4.5) * 0.35) * near;
    // The dark under the car, and its own light on the bridge around it.
    vec2 c = world.xz;
    float under_ = length(max(abs(c - vec2(0.05, 0.0)) - vec2(1.85, 0.72), 0.0)), dark = 1.0 - smoothstep(0.0, 0.42, under_), ao = 1.0 - 0.88 * dark;
    float reach = /*N*/SHARED.reach/*n*//*F*/1.0/*f*/;
    vec3 col = base * (sunshine() * sun.y * reach + shade(n) + lamps * 0.8) * ao;
    // It shines out of the floor, so the shadow of the car only dims it.
    glow *= (1.0 - 0.62 * dark) * mix(0.80, 1.0, reach);
    vec3 halo = gas(hueA.rgb) * exp(-under_ * under_ * 3.2) * (0.22 + 0.8 * bass + 0.7 * nitro) * mix(0.55, 0.30, light);
    glow += halo * (0.5 + 0.5 * vein);
    vec2 q2 = vec2(c.x - 2.1, abs(c.y) - 0.70);
    float beam = q2.x > 0.0 ? exp(-q2.y * q2.y / ((0.25 + q2.x * 0.22) * (0.25 + q2.x * 0.22))) * smoothstep(0.0, 0.9, q2.x) / (1.0 + q2.x * q2.x * 0.020) : 0.0;
    glow += (base * 2.0 + 0.02) * vec3(1.0, 0.96, 0.90) * beam * mix(1.0, 0.10, light) * (1.0 + 0.6 * nitro);
    vec2 r2 = vec2((c.x + 2.9) * 0.55, c.y * 0.8);
    glow += (base * 2.0 + 0.015) * vec3(1.0, 0.05, 0.03) * exp(-dot(r2, r2)) * smoothstep(-1.5, -2.6, c.x) * (0.8 + 3.5 * rise.w) * mix(1.0, 0.4, light);
    // By day light does not show on a pale floor: it stains it.
    float strong = max(glow.r, max(glow.g, glow.b));
    vec3 stain = mix(col, glow / max(strong, 1e-3) * (0.50 + 0.30 * min(strong, 1.4)), clamp(strong * 1.1, 0.0, 0.90));
    col = mix(col + glow, stain, light);
    // Ice mirrors more the flatter one looks at it, and least where the strands are.
    float mirror = mix(0.22, 0.88, pow(1.0 - face, 3.0)) * (1.0 - 0.45 * solid_) * mix(1.0, 0.7, light);
    col = mix(col, heaven(vec3(-look.x, 0.03, -look.z)), smoothstep(110.0, 255.0, away));
/*N*/    COLOR_SUM = vec4(col, 1.0 - mirror * 0.66 * smoothstep(255.0, 60.0, away));
/*n*//*F*/    FRAGCOLOR = vec4(col, 1.0 - mirror * 0.66 * smoothstep(255.0, 60.0, away));
/*f*/}
