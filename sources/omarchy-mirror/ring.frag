VARYING vec2 spot;
VARYING float away;

uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash(vec2 p) { ivec2 i = ivec2(floor(p + 0.5)); return float(scramble(uint(i.x) + scramble(uint(i.y) + 0x3c6ef372u)) >> 8) / 16777216.0; }
float line(float x, float at, float wide) { float w = fwidth(x) * 1.1 + 1e-5; return clamp((wide - abs(x - at)) / w + 0.5, 0.0, 1.0); }
float noise1(float x, float lap) { float i = floor(x), f = fract(x); f = f * f * (3.0 - 2.0 * f); return mix(hash(vec2(mod(i, lap), 5.0)), hash(vec2(mod(i + 1.0, lap), 5.0)), f); }
float square(vec2 p, float a) { p = mat2(cos(a), sin(a), -sin(a), cos(a)) * p; return max(abs(p.x), abs(p.y)); }

// A ring of fire with a sigil in it: circles, squares and ticks that turn against each
// other around the mark.
void MAIN()
{
    // The rim is at 0.72 of the picture, so the sparks have room.
    vec2 p = spot / 0.72;
    float r = length(p), a = atan(p.y, p.x);
    if (r > 1.38) discard;
    float t = time * 0.5, kick_ = 1.0 + 0.8 * kick;
    float ragged = noise1((a / 6.2832 + 0.5) * 40.0 + time * 6.0, 40.0) * 0.6 + noise1((a / 6.2832 + 0.5) * 130.0 + time * 17.0, 130.0) * 0.4;
    float fire = exp(-abs(r - 1.0 - 0.02 * ragged) * mix(60.0, 26.0, ragged)) * (0.7 + 1.5 * ragged) * kick_;
    fire += smoothstep(1.38, 1.0, r) * step(1.0, r) * pow(ragged, 4.0) * 0.55;
    float draw = 0.0;
    draw += line(r, 0.90, 0.006) + line(r, 0.86, 0.003) + line(r, 0.585, 0.004) + line(r, 0.555, 0.003);
    draw += line(square(p, t * 0.6), 0.605, 0.004) + line(square(p, 0.7854 + t * 0.6), 0.605, 0.004) + line(square(p, -t * 0.4), 0.395, 0.003);
    // Ticks between two circles, as on a dial.
    float dial = abs(fract((a + t * 0.8) / 6.2832 * 72.0) - 0.5), some = step(0.35, hash(vec2(floor((a + t * 0.8) / 6.2832 * 72.0), 2.0)));
    draw += step(0.862, r) * step(r, 0.898) * smoothstep(0.30, 0.20, dial) * some * 0.8;
    float six = abs(fract((a - t * 0.5) / 6.2832 * 6.0) - 0.5) / 6.0 * 6.2832 * r;
    draw += line(six, 0.0, 0.004) * step(0.585, r) * step(r, 0.86) * 0.8;
    vec2 m = vec2(fract((a - t * 0.5) / 6.2832 * 6.0) - 0.5, (r - 0.72) * 1.0);
    draw += line(length(vec2(m.x / 6.0 * 6.2832 * 0.72, m.y)), 0.085, 0.004);
    vec4 mark = texture(mask, clamp(vec2(p.x, -p.y) * 0.62 + 0.5, 0.0, 1.0));
    // It opens for whoever comes near.
    float open = smoothstep(18.0, 75.0, away), seen = smoothstep(980.0, 640.0, away) * smoothstep(0.0, 6.0, away);
    float inner = (min(draw, 1.4) * 0.85 + mark.r * 1.25 + mark.g * 0.25) * open;
    vec3 hot = mix(hueY.rgb, hueR.rgb, 0.35);
    vec3 col = hot * (fire * 1.5 + inner) + vec3(1.0, 0.95, 0.85) * (max(fire - 0.9, 0.0) * 0.9 + mark.r * open * 0.35 * kick_);
    float veil = (1.0 - smoothstep(0.96, 1.0, r)) * open;
    float strength = clamp(max(fire, max(inner, veil * mix(0.26, 0.10, light))), 0.0, 1.0) * seen;
    col = mix(col, hot * 0.35, clamp(veil * 0.8 - inner - fire, 0.0, 1.0));
    col = mix(col, mix(hot, hueR.rgb, 0.4) * mix(1.0, 0.85, inner), light);
    FRAGCOLOR = vec4(col, strength);
}
