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
    // Here they are of the same metal as the blades, and their light is that of the bridge.
    vec3 own_gas = mix(gas_, bow(shimmer(here.x + at.x, own.x * 0.5) + 0.02 * own.y + k * 0.05), 0.65);
    vec3 metal = mix(sky.rgb * 0.24 + ink.rgb * 0.010, mix(vec3(0.50, 0.53, 0.58), sky.rgb, 0.25), light), back_ = reflect(-look, n);
    vec3 c = lit(metal, n, lamps * 1.2) + heaven(vec3(back_.x, abs(back_.y), back_.z)) * (0.10 + 0.5 * pow(1.0 - max(dot(n, look), 0.0), 3.0));
    c += own_gas * face * (0.03 + 0.70 * level * level + 0.22 * chase + 0.6 * open_) * mix(1.0, 0.55, light) * (0.5 + 0.5 * heat);
    c += own_gas * (1.0 - face) * 0.17 * heat * power();
    c += (own_gas * (tube * 1.35 + halo * 0.20) + mix(own_gas, vec3(1.0), 0.45) * tube * (0.22 * heat + 0.6 * open_)) * face * heat * mix(1.0, 0.80, light);
    // Close by, it keeps its color and does not run into white.
    c /= 1.0 + c * 0.12;
    c = mix(c, heaven(vec3(-look.x, 0.05, -look.z)), smoothstep(120.0, 262.0, away));
    // The mark goes on below: bright through the wet road, sinking into the sea beside it.
    if (at.y < 0.0) c *= mix(mix(1.5, 0.9, light), exp(at.y * 0.16) * 0.8, smoothstep(7.0, 7.7, abs(at.z)));
    FRAGCOLOR = vec4(min(c, vec3(5.0)), 1.0);
}
