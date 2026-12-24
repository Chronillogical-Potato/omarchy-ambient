VARYING vec3 dir;
VARYING vec4 seen;

uint scramble(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float hash3(vec3 p) { ivec3 i = ivec3(p); return float(scramble(uint(i.x) * 0x9e3779b1u + uint(i.y) * 0x85ebca77u + uint(i.z) * 0xc2b2ae3du + 0x3c6ef372u) >> 8) / 16777216.0; }

// The sky and its clouds come from a small picture, being soft; the stars are sharp.
void MAIN()
{
    vec2 q = seen.xy / seen.w * 0.5 + 0.5;
    vec3 col = texture(picture, vec2(q.x, 1.0 - q.y)).rgb;
    col *= col;
    vec3 d = normalize(dir), a = abs(d);
    vec2 uv = a.x > a.y && a.x > a.z ? d.yz / a.x : (a.y > a.z ? d.xz / a.y : d.xy / a.z);
    float face = a.x > a.y && a.x > a.z ? sign(d.x) : (a.y > a.z ? 3.0 * sign(d.y) : 5.0 * sign(d.z));
    vec2 g = uv * 90.0;
    float s = hash3(vec3(floor(g), face));
    if (s > 0.97) {
        // Only where the clouds let them through.
        float clear = 1.0 - smoothstep(0.02, 0.22, dot(col - sky.rgb * 0.4, vec3(0.333)));
        float star = smoothstep(0.26, 0.0, length(fract(g) - 0.5));
        col += mix(ink.rgb, hueC.rgb, 0.3) * star * clear * (1.0 - light) * (0.45 + 0.35 * sin(time * (1.0 + floor(fract(s * 91.0) * 600.0) * 0.005) + s * 700.0));
    }
    FRAGCOLOR = vec4(col, 1.0);
}
