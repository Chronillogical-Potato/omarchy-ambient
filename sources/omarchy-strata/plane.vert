VARYING vec2 spot;
VARYING vec2 rolled;
VARYING vec3 dye0;
VARYING vec3 dye1;
VARYING vec3 dye2;
VARYING vec3 dye3;
VARYING vec3 dye4;
VARYING vec3 dye5;

// The theme's colors in a circle, as deep as they go.
vec3 deep_(vec3 c) { float low = min(c.r, min(c.g, c.b)), high = max(c.r, max(c.g, c.b)); return mix(max(c - low * 0.80, 0.0) * high / max(high - low * 0.80, 0.05), c * 0.96, light * 0.35); }
vec3 dye(int n)
{
    n = (n + int(first + 0.5)) % 6;
    vec3 c = deep_(n < 3 ? (n == 0 ? hueR.rgb : n == 1 ? hueY.rgb : hueG.rgb) : n == 3 ? hueC.rgb : n == 4 ? hueB.rgb : hueM.rgb); float high = max(c.r, max(c.g, c.b)), gray_ = 1.0 - smoothstep(0.02, 0.20, high - min(c.r, min(c.g, c.b)));
    return mix(c, mix(c / max(high, 0.5), sky.rgb, 0.12 + 0.45 * gray_), light);
}
void MAIN()
{
    // All of the picture, whatever its shape: 1 is half its height.
    spot = VERTEX.xy * 0.02 * vec2(aspect, 1.0);
    rolled = vec2(cos(roll), sin(roll));
    dye0 = dye(0); dye1 = dye(1); dye2 = dye(2); dye3 = dye(3); dye4 = dye(4); dye5 = dye(5);
    POSITION = vec4(VERTEX.x * 0.02, VERTEX.y * 0.02 * NDC_Y_UP, 0.0, 1.0);
}
