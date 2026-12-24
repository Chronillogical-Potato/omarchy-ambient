VARYING vec3 world;
VARYING vec3 side;
VARYING vec4 trait;
VARYING float across;
VARYING float thin;

void MAIN()
{
    world = VERTEX;
    // Threads hum while they are pulled.
    if (pulled > 0.0) {
        vec3 a = normalize(cross(NORMAL, vec3(0.2, 0.9, 0.3)));
        float slack = min(UV0.y * 0.05, 1.0) * (1.0 - 0.8 * lit);
        world += a * (sin(UV0.y * 0.22 - time * 1.9 + UV1.x * 6.0) * 0.55 + sin(UV0.y * 1.1 - time * 7.0 + UV1.x * 40.0) * 0.05) * slack;
    }
    vec3 eye = CAMERA_POSITION - world;
    float away = length(eye);
    side = normalize(cross(NORMAL, eye / away));
    // Never thinner than a pixel can show; what is missing is taken from its light.
    float wide = abs(UV0.x) * (1.0 - smoothstep(grown - 5.0, grown, abs(UV0.y)));
    float least = away * hair;
    thin = clamp(wide / max(least, 1e-5), 0.0, 1.0);
    across = sign(UV0.x);
    trait = vec4(UV1.x, UV0.y, UV1.y, away);
    world += side * across * max(wide, wide > 0.0 ? least : 0.0);
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
