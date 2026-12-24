VARYING vec3 at;
VARYING vec3 out_;
VARYING vec3 moment;
VARYING vec2 place;
VARYING float face;
VARYING float inner;
VARYING float loud;
VARYING float beat;

// The theme's colors in a circle, as deep as they go.
vec3 deep_(vec3 c) { float low = min(c.r, min(c.g, c.b)), high = max(c.r, max(c.g, c.b)); return mix(max(c - low * 0.80, 0.0) * high / max(high - low * 0.80, 0.05), c * 0.96, light * 0.35); }
vec3 hue_(float n)
{
    n = mod(n + first, 6.0); int i = int(n);
    vec3 all[7] = vec3[7](hueR.rgb, hueY.rgb, hueG.rgb, hueC.rgb, hueB.rgb, hueM.rgb, hueR.rgb);
    return deep_(mix(all[i], all[i + 1], smoothstep(0.3, 0.7, n - float(i))));
}
float cover(float d, float px) { return clamp(d / px + 0.5, 0.0, 1.0); }

void MAIN()
{
    vec3 N = normalize(out_), V = normalize(CAMERA_POSITION - at), L = normalize(vec3(-0.45, 0.80, 0.55)); if (dot(N, V) < 0.0) N = -N;
    float day = max(dot(N, L), 0.0), rim = pow(1.0 - clamp(dot(N, V), 0.0, 1.0), 3.0); vec3 R = reflect(-V, N);
    float shine = pow(max(dot(R, L), 0.0), 40.0), ago = moment.x;
    // Its moments, one after another, each of its color, and the seams between them.
    float t = (mod(flow, 600.0) - ago + 600.0) * rate, k = floor(t), f = t - k, w = max(fwidth(t), 1e-4), seam = 1.0 - cover(min(f, 1.0 - f) - 0.05, w); seam *= 1.0 - smoothstep(0.15, 0.5, w);
    float edge = 0.0; { float d = (texture(outline, place / 3.3333333 + 0.5).r - 0.5) * 8.0; edge = smoothstep(-0.22, -0.10, d) * face; }
    vec3 base = hue_(stuff < 1.5 ? k * 0.5 + moment.y * 2.0 : ago * 0.32 + moment.y * 2.0), next = hue_(k * 0.5 + 3.0 + moment.y * 2.0), c, paper;
    vec3 hot = mix(hue_(moment.y * 2.0 + 1.0), vec3(1.0), 0.72);
    if (stuff < 0.5) {              // Lacquer, moment by moment.
        c = base * (0.16 + 0.95 * day + 0.18 * (0.5 + 0.5 * N.y)) + shine * 0.9 + rim * next * 0.6; c = mix(c, base * 0.10, seam);
        paper = mix(base * (0.62 + 0.42 * day) + shine * 0.5, ink.rgb, seam * 0.7);
    } else if (stuff < 1.5) {       // Every other one of light.
        float on = step(0.5, fract(k * 0.5)); c = mix(sky.rgb * 0.35 * (0.4 + day) + base * 0.10, base * (0.75 + 0.35 * day), on) + rim * base * 0.8 + shine * 0.5;
        paper = mix(mix(sky.rgb, ink.rgb, 0.80 - 0.15 * day), base * (0.70 + 0.35 * day), on);
    } else if (stuff < 2.5) {       // Silk, from color to color.
        float fold_ = 0.5 + 0.5 * sin(place.x * 9.0 + place.y * 9.0 + ago * 2.0); c = base * (0.25 + 0.75 * day + 0.25 * fold_) + mix(base, vec3(1.0), 0.4) * rim * 0.9 + shine * 0.7;
        paper = base * (0.66 + 0.40 * day) + shine * 0.4;
    } else {                        // Chrome.
        float band = smoothstep(-0.12, 0.22, R.y + 0.25 * sin(R.x * 4.0)); c = mix(next * 0.10, mix(base, vec3(1.0), 0.40), band) * (0.6 + 0.5 * day) + shine * 1.6; c = mix(c, base * 1.2, seam * 0.8);
        paper = mix(base * 0.35, mix(base, vec3(1.0), 0.40), band) + shine;
    }
    // What was heard stays in it: where there was a beat, light.
    c *= 1.0 + 0.45 * loud; c = mix(c, mix(base, vec3(1.0), 0.18) * 1.30, clamp(beat, 0.0, 1.0) * 0.65); paper = mix(paper, mix(base, vec3(1.0), 0.25), clamp(beat, 0.0, 1.0) * 0.5);
    c = mix(c, paper, light);
    // In it, it gets dark soon.
    float deep = inner * (1.0 - 0.45 * exp(-ago * 2.6) * cut); c *= mix(1.0, 0.10, deep); paper = mix(ink.rgb, base, 0.35); c = mix(c, paper, deep * light * 0.8);
    // The present is made of light, and what has just been still glows.
    float glow = exp(-ago * 3.2) * cut;
    c = mix(c, hot * 0.9, glow * (1.0 - face) * mix(0.55, 0.20, light) * (1.0 - inner * 0.7));
    vec3 front_ = mix(mix(hot, vec3(1.0), 0.6) * (1.10 + 0.5 * kick), mix(ink.rgb, hue_(moment.y * 2.0 + 1.0), 0.20), light);
    c = mix(c, mix(front_, hue_(moment.y * 2.0 + 1.0) * mix(1.0, 0.8, light), edge * 0.8), face * step(moment.z, 0.5) * cut);
    // The far past is lost in the air.
    c = mix(c, mix(hue_(3.0) * 0.22, mix(sky.rgb, hue_(3.0), 0.45), light), smoothstep(0.35, 1.0, ago / span) * 0.85);
    FRAGCOLOR = vec4(c, 1.0);
}
