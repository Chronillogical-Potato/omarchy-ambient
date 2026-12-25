VARYING vec3 world;
VARYING vec3 turned;
VARYING vec2 spot;
VARYING vec2 kind;
VARYING vec3 own;
VARYING vec3 lampsA;
VARYING vec3 lampsB;
/*B*/VARYING float shoulder;
/*b*/
@common
/*B*/// Reads y off knots along x, eased between them.
float shelf(float x)
{
    const vec2 K[9] = vec2[9](vec2(1.43, 0.545), vec2(1.30, 0.610), vec2(1.10, 0.680), vec2(0.97, 0.720), vec2(0.72, 0.812), vec2(0.04, 0.800), vec2(-0.65, 0.664), vec2(-1.08, 0.602), vec2(-1.86, 0.583));
    if (x > K[0].x) return 0.589 * (2.355 - x);
    float y = K[8].y;
    for (int i = 0; i < 8; ++i) if (x <= K[i].x && x > K[i + 1].x) { float t = (K[i].x - x) / (K[i].x - K[i + 1].x); y = mix(K[i].y, K[i + 1].y, mix(t, t * t * (3.0 - 2.0 * t), 0.4)); }
    return y;
}
/*b*/void MAIN()
{
    // Said here, for the materials without lights. The shadow needs no more than this.
    POSITION = MODELVIEWPROJECTION_MATRIX * vec4(VERTEX, 1.0);
#if !QSSG_ENABLE_ORTHO_SHADOW_PASS
    own = VERTEX;
    world = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
    turned = mat3(MODEL_MATRIX) * NORMAL;
    spot = UV0;
    kind = UV1;
/*B*/    shoulder = shelf(VERTEX.x);
/*b*/    // The light of the marks and the walls, on either side of the sheet: neon() for
    // both at once, with the marks as the scene has worked them out for this frame.
    vec3 n = turned / max(length(turned), 1e-5), a = vec3(0.0), b = vec3(0.0);
    int first = int(floor((here.x + world.x) / GATE) - floor(here.x / GATE)) + 4;
    for (int i = first; i < first + 4; ++i) {
        vec4 l = i < 4 ? lamp0[i] : i < 8 ? lamp1[i - 4] : lamp2[i - 8], w = i < 4 ? pose0[i] : i < 8 ? pose1[i - 4] : pose2[i - 8];
        vec3 way = vec3(l.w - world.x, 5.4 - world.y, clamp(world.z, -3.0, 3.0) * 0.6 + 2.6 * w.y - world.z);
        float d2 = dot(way, way), facing = dot(n, way) * inversesqrt(d2);
        l.rgb /= 1.0 + d2 * 0.030;
        a += l.rgb * (0.25 + 0.75 * max(facing, 0.0));
        b += l.rgb * (0.25 + 0.75 * max(-facing, 0.0));
    }
/*U*/    vec3 side = tint((here.x + world.x) / GATE) * (0.10 + 0.22 * abs(n.z)) * (0.8 + 0.8 * bass + 1.2 * wave(world.x));
    lampsA = (a * 0.62 + side) * power();
    lampsB = (b * 0.62 + side) * power();
/*u*//*V*/    vec3 side = bow(shimmer(here.x + world.x, world.z)) * (0.8 + 0.8 * bass + 1.2 * wave(world.x));
    lampsA = (a * 0.62 + side * (0.12 + 0.20 * abs(n.z) + 0.40 * max(-n.y, 0.0))) * power();
    lampsB = (b * 0.62 + side * (0.12 + 0.20 * abs(n.z) + 0.40 * max(n.y, 0.0))) * power();
/*v*/#endif
}
