VARYING vec3 world;
VARYING vec3 face;
VARYING vec3 warm;
VARYING float side;
VARYING float heat;

void MAIN()
{
    vec3 n = normalize(face), toEye = normalize(CAMERA_POSITION - world), toDisk = normalize(-world);
    float near = 1.0 / (1.0 + dot(world, world) * 0.00004);
    // Lit by the disk it is falling to, which also grazes its edges, and just
    // enough from the camera's side to tell what it is.
    float lit = max(dot(n, toDisk), 0.0);
    float rim = pow(1.0 - max(dot(n, toEye), 0.0), 2.5) * max(dot(-toEye, toDisk) * 0.5 + 0.5, 0.0);
    float fill = max(dot(n, toEye), 0.0);
    // Pale stone on the faces and dark in the cuts, so the mark reads by shape.
    float cut = step(0.75, side);
    vec3 rock = mix(sky.rgb, ink.rgb, 0.62) * mix(1.0, 0.16, cut);
    vec3 col = rock * (0.10 + 0.62 * fill * fill) + warm * (lit * 1.9 * near + rim * mix(0.35, 0.7, cut) + heat + flare * lit);
    col += mix(warm, hueD.rgb, 0.5) * step(0.25, side) * step(side, 0.75) * (0.18 + lit * 0.9);
    vec3 day = mix(mix(sky.rgb, ink.rgb, 0.55), warm, 0.45) * (0.62 + 0.38 * fill) * mix(1.0, 0.6, cut) + warm * heat * 0.3;
    FRAGCOLOR = vec4(mix(col, day, light), 1.0);
}
