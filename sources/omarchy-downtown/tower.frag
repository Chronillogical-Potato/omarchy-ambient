VARYING vec3 world;
VARYING vec3 face;
VARYING vec4 trait;
VARYING vec2 within;

// Whole numbers: a hash made of sines differs from pixel to pixel on Apple GPUs.
uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash(vec2 p) { ivec2 i = ivec2(floor(p * 64.0 + 0.5)); return float(scramble(uint(i.x) + scramble(uint(i.y) + 0x3c6ef372u)) >> 8) / 16777216.0; }

void MAIN()
{
    float seed = trait.x, mark = trait.y, tall = trait.z, power = trait.w;
    float along = clamp(0.5 - world.z / 450.0, 0.0, 1.0);
    vec3 hue = mix(mix(hueC.rgb, hueA.rgb, smoothstep(0.0, 0.6, along)), hueB.rgb, smoothstep(0.6, 1.0, along));
    bool roof = face.y > 0.5;
    vec3 n = normalize(face);
    float key = max(dot(n, normalize(vec3(-0.5, 0.75, 0.45))), 0.0);

    vec3 wall = mix(sky.rgb, ink.rgb, 0.05 + seed * 0.05);
    vec3 col = (wall + hue * 0.035) * (0.45 + 0.65 * key);
    vec3 paper = mix(vec3(1.0), sky.rgb, 0.7) * (0.52 + 0.46 * key);

    if (roof) {
        vec2 e = abs(within - 0.5) * 2.0;
        float rim = smoothstep(0.80, 0.94, max(e.x, e.y));
        // Light running through the mark, street by street.
        float run = fract((world.x + world.z) / 460.0 - time * 0.109976066);
        float pulse = exp(-run * 7.0);
        vec3 lamp = hue * (1.15 + 0.7 * rim + pulse * 1.7) * power;
        col = mix(col + hue * rim * 0.26 * power, lamp, mark);
        paper = mix(paper, hue * (0.85 + 0.25 * pulse), mark);
        // Beacons on the tallest roofs.
        float beacon = step(86.0, tall) * (1.0 - mark) * smoothstep(0.45, 0.2, max(e.x, e.y)) * step(0.5, fract(time * 0.600014135 + seed));
        col += hueE.rgb * beacon * 3.0;
        paper = mix(paper, hueE.rgb, beacon);
    } else {
        float across = abs(face.x) > 0.5 ? world.z : world.x;
        vec2 w = vec2(across / 1.45, world.y / 2.1);
        vec2 id = floor(w), f = fract(w);
        float blur = max(fwidth(w.x), fwidth(w.y));
        float sharp = 1.0 - smoothstep(0.35, 1.1, blur);
        float pane = smoothstep(0.14, 0.22, f.x) * smoothstep(0.86, 0.78, f.x) * smoothstep(0.2, 0.3, f.y) * smoothstep(0.84, 0.74, f.y);
        float who = hash(id + seed * 91.0 + face.xz * 13.0);
        float awake = 0.26 + busy * 0.45;
        // Now and then somebody goes home.
        float shift = hash(id * 1.7 + mod(floor(time * 0.130029589 + who * 9.0), 817.0) + seed);
        float on = step(1.0 - awake, shift);
        vec3 warm = mix(mix(hueD.rgb, ink.rgb, 0.5), who < 0.2 ? hue : hueD.rgb, 0.35);
        float mean = awake * 0.62;
        col += warm * mix(mean, on * pane * (0.9 + 1.5 * who), sharp) * power;
        paper = mix(paper, ink.rgb, mix(0.12, pane * 0.28, sharp) * (0.6 + 0.4 * who));

        // The mark's towers wear their colors down the corners.
        float corner = smoothstep(0.86, 0.95, abs(within.x - 0.5) * 2.0);
        float crown = smoothstep(tall - 7.0, tall, world.y);
        float climb = exp(-fract(world.y / 60.0 - time * 0.349981720 + seed * 0.3) * 5.0);
        col += hue * mark * (corner * (0.35 + climb * 1.3) + crown * 0.9) * power;
        paper = mix(paper, hue, mark * clamp(corner * 0.5 + crown * 0.75, 0.0, 1.0));
        // Street light climbing the first floors.
        col += mix(hueD.rgb, hue, 0.5) * exp(-max(world.y, 0.0) * 0.13) * 0.62 * min(power, 1.0);
        paper *= 0.78 + 0.22 * smoothstep(0.0, 16.0, world.y);
    }

    float t = distance(world.xz, touch.xz);
    col += mix(wall, hue, 0.4) * exp(-t * t * 0.0011) * touching * (0.4 + key) * 0.7;
    float far = smoothstep(420.0, 1350.0, distance(world, CAMERA_POSITION));
    vec3 haze = mix(sky.rgb * 0.55 + mix(hueB.rgb, hueA.rgb, 0.5) * 0.30, mix(vec3(1.0), sky.rgb, 0.5), light);
    FRAGCOLOR = vec4(mix(mix(col, paper, light), haze, far), 1.0);
}
