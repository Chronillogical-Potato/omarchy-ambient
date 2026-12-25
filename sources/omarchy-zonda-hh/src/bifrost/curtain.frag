VARYING vec2 at;
VARYING vec3 place;

@common
void MAIN()
{
    float s = at.x, up = at.y, x = s - here.x, far = place.z, a = fwidth(s);
    if (place.x < 0.02 || far < 1.0 || far > 250.0) { FRAGCOLOR = vec4(0.0); return; }
    // Rays that stand side by side; the fine ones only where they can be seen.
    float slow = lapnoise(vec2(s * 0.4375 + place.y * 13.0 + 0.6 * sin(time * 0.3 + s * 6.2831853 / 48.0), time * 0.35), 2688.0), fast = a < 0.4 ? lapnoise(vec2(s * 1.875, time * 0.9 + place.y * 7.0), 11520.0) : 0.5;
    float ray = mix(slow, fast, 0.35 * smoothstep(0.4, 0.1, a)), tall = 0.25 + 0.75 * ray;
    float veil = smoothstep(0.0, 0.05, up) * exp(-up * 3.2 / tall) * smoothstep(0.74, 0.40, up), foot = exp(-up * 22.0);
    // From the color of the bridge at its foot to those next to it on the bow.
    float t = shimmer(s, 0.0) + 0.10;
    vec3 c = mix(bow(t), bow(t + 0.30), smoothstep(0.05, 0.75, up)) * (veil * (0.35 + 0.9 * ray) + foot * 0.45);
    float level = heard(fract(s / 64.0));
    c *= smoothstep(0.02, 0.45, place.x) * (0.34 + 0.75 * level + 0.35 * treble + 0.9 * wave(x) + 0.25 * nitro);
    // Not in the face of whoever stands next to it, and into the haze far off.
    c *= smoothstep(1.0, 5.0, far) * smoothstep(250.0, 110.0, far);
    float most = max(c.r, max(c.g, c.b));
    c *= mix(1.0, 0.62, light);
    FRAGCOLOR = vec4(c, light * clamp(most * 0.95, 0.0, 0.85));
}
