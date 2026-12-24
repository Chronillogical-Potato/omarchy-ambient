VARYING vec3 world;
VARYING vec3 turned;
VARYING vec3 own;
VARYING vec3 at;
VARYING vec3 gas_;
VARYING vec2 burn;
VARYING vec3 lamps;

@common
void MAIN()
{
    vec3 look = CAMERA_POSITION - world, n = normalize(turned);
    float away = length(look), k = floor(own.z + 0.5), heat = burn.y, face = smoothstep(0.5, 0.8, abs(n.x));
    look /= away;
    // Meters in from the outline of the mark, which has a tube all along it.
    float d = (0.5 - texture(outline, (own.xy + 12.5) / 25.0).r) * 8.0 * SIZE, a = fwidth(d) + 1e-3;
    float tube = smoothstep(0.060 + a, 0.060, abs(d - 0.22)) / (1.0 + max(a - 0.12, 0.0) * 5.0), halo = exp(-abs(d - 0.22) * 5.0);
    // Its strokes are a dial of the music, from the low notes at the foot to the high
    // ones at the top; a light goes around it, and a ring opens as the car goes through.
    float turn_ = atan(own.x, -own.y), level = heard(abs(turn_) / 3.1416), r = length(own.xy);
    float chase = pow(0.5 + 0.5 * cos(turn_ - time * 2.2 - k * 0.9), 10.0), wide_ = (r - 3.5 + at.x * 0.22) * 0.8, open_ = exp(-wide_ * wide_) * step(at.x, 0.0);
    vec3 c = lit(mix(mix(sky.rgb, ink.rgb, 0.08) * 0.34 + 0.004, mix(sky.rgb, vec3(0.10, 0.12, 0.16), 0.82) * 0.50, light), n, lamps);
    c += gas_ * face * (0.05 + 0.85 * level * level + 0.28 * chase + 0.6 * open_) * mix(1.0, 0.55, light) * (0.5 + 0.5 * heat);
    c += gas_ * (1.0 - face) * 0.17 * heat * power();
    c += (gas_ * (tube * 1.35 + halo * 0.20) + mix(gas_, vec3(1.0), 0.45) * tube * (0.22 * heat + 0.6 * open_)) * face * heat * mix(1.0, 0.80, light);
    // Close by, it keeps its color and does not run into white.
    c /= 1.0 + c * 0.12;
    c = mix(c, heaven(vec3(-look.x, 0.05, -look.z)), smoothstep(120.0, 262.0, away));
    // The mark goes on below: bright through the wet road, sinking into the sea beside it.
    if (at.y < 0.0) c *= mix(mix(1.5, 0.9, light), exp(at.y * 0.16) * 0.8, smoothstep(7.0, 7.7, abs(at.z)));
    FRAGCOLOR = vec4(min(c, vec3(5.0)), 1.0);
}
