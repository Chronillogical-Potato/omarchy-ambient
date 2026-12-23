VARYING vec3 world;
VARYING vec4 trait;
VARYING vec2 calm;

// Shared by all that touches the water: where a point of the calm sea is now.
// `wave` is the great wave: where its crest is, how tall, and which way it
// breaks. k comes back as how high up the wave the point is.
vec3 sea(vec2 a, out float k, out float tall)
{
    vec3 p = vec3(a.x, 0.0, a.y);
    vec2 d1 = vec2(0.92, 0.39), d2 = vec2(-0.55, 0.83), d3 = vec2(0.99, -0.12);
    float f1 = dot(a, d1) * 0.115 + time * 0.95, f2 = dot(a, d2) * 0.19 + time * 1.2, f3 = dot(a, d3) * 0.06 - time * 0.55;
    p.y = (sin(f1) * 1.15 + sin(f2) * 0.6 + sin(f3) * 1.5) * swell;
    p.xz += (d1 * cos(f1) * 1.5 + d2 * cos(f2) * 0.8) * swell;
    float s = (a.x - wave.x) * wave.z + 0.0035 * (a.y - 8.0) * (a.y - 8.0);
    tall = wave.y * smoothstep(58.0, 30.0, a.y) * smoothstep(-62.0, -6.0, a.y) * (0.94 + 0.06 * sin(a.y * 0.35 + time));
    // Long back, steep front.
    float w = s > 0.0 ? 12.0 : 25.0;
    k = exp(-s * s / (w * w));
    float lip = exp(-(s - 4.5) * (s - 4.5) / 14.0);
    p.x += wave.z * tall * (0.62 * smoothstep(0.35, 1.0, k) + 0.30 * lip);
    p.y += tall * (k - 0.27 * lip);
    return p;
}

void MAIN()
{
    // Rows crowd toward the camera; columns fan out with distance.
    float v = pow(1.0 - UV0.y, 2.4);
    float z = 96.0 - 900.0 * v;
    float wide = 125.0 + (96.0 - z) * 1.15;
    calm = vec2((UV0.x - 0.5) * 2.0 * wide, z);
    // The great wave needs the columns closest.
    float near = exp(-(calm.x - wave.x) * (calm.x - wave.x) / 1800.0) * step(-70.0, z);
    calm.x -= (calm.x - wave.x) * near * 0.45;
    float k, tall;
    world = sea(calm, k, tall);
    float far = smoothstep(-200.0, -620.0, z);
    world.y *= 1.0 - far;
    trait = vec4(k, tall, (calm.x - wave.x) * wave.z + 0.0035 * (z - 8.0) * (z - 8.0), far);
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
