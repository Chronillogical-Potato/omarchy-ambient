VARYING vec3 world;
VARYING vec3 face;
VARYING vec3 cover;
VARYING vec3 at;
VARYING float lit;
VARYING float side;

// Whole numbers: a hash made of sines differs from pixel to pixel on Apple GPUs.
uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash(vec2 p) { ivec2 i = ivec2(floor(p * 64.0 + 0.5)); return float(scramble(uint(i.x) + scramble(uint(i.y) + 0x3c6ef372u)) >> 8) / 16777216.0; }

void MAIN()
{
    vec3 n = normalize(face);
    vec3 toEye = CAMERA_POSITION - world;
    float far = length(toEye);
    toEye /= far;
    // One lamp in the middle of the room, one the reader carries.
    vec3 lamp = -world;
    float dl = length(lamp);
    float warm = (0.30 + 0.70 * abs(dot(n, lamp / dl))) * 15000.0 / (dl * dl + 5000.0);
    float mine = max(dot(n, toEye), 0.0) * 9000.0 / (far * far + 9000.0);
    vec3 glow = mix(hueD.rgb, vec3(1.0), 0.45);

    // Lit books shine by themselves; the lamp hardly shows on them.
    float self = clamp(lit * 2.4, 0.0, 1.0);
    vec3 base = cover * mix(1.0, 0.16, self);
    float gilt = 0.0;
    if (side > 1.5) {
        // Bands and a line of lettering down the spine.
        float y = at.y;
        gilt = step(abs(y - 0.12), 0.018) + step(abs(y - 0.88), 0.018) + step(abs(y - 0.80), 0.010);
        float letter = step(0.35, hash(floor(vec2(y * 26.0, cover.r * 97.0 + cover.g * 31.0)))) * step(abs(at.x - 0.5), 0.17) * step(0.28, y) * step(y, 0.70);
        gilt = clamp(gilt + letter * 0.75, 0.0, 1.0);
        base *= 0.75 + 0.5 * smoothstep(0.5, 0.0, abs(at.x - 0.5));
    } else if (side > 0.5) {
        // Pages.
        base = mix(ink.rgb, vec3(1.0), 0.2) * (0.30 + 0.16 * step(0.5, fract(at.x * 9.0)));
    }
    vec3 col = base * (glow * warm * 1.55 + mine * 0.55 + 0.03);
    col += mix(hueD.rgb, ink.rgb, 0.3) * gilt * (warm * 0.7 + mine * 0.35);
    col += cover * lit * (side > 1.5 ? (0.35 + 1.75 * at.y * at.y + 0.3 * smoothstep(0.42, 0.5, abs(at.x - 0.5))) * (1.0 - gilt * 0.55) : 0.30);
    vec3 dust = sky.rgb * 0.35 + hueA.rgb * 0.02;
    float haze = 1.0 - exp(-max(far - 90.0, 0.0) * 0.0034);
    col = mix(col, dust, haze * (1.0 - min(lit, 1.0) * 0.5));

    // By day: shaded cloth, white page edges and lettering that is only a
    // little darker than its spine.
    vec3 day = side > 0.5 && side < 1.5 ? mix(sky.rgb, ink.rgb, 0.10 + 0.08 * step(0.5, fract(at.x * 9.0))) : cover;
    vec3 paper = day * (0.80 + 0.16 * abs(n.y) + 0.12 * mine + 0.08 * warm);
    paper = mix(paper, cover * (0.86 + 0.14 * max(dot(n, toEye), 0.0)), clamp(lit, 0.0, 1.0) * 0.8);
    paper = mix(paper, mix(paper * 0.72, vec3(1.0), clamp(lit, 0.0, 1.0) * 0.55), gilt * 0.7);
    paper = mix(paper, sky.rgb, haze * 0.8);
    FRAGCOLOR = vec4(mix(col, paper, light), 1.0);
}
